#include "sampler.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSet>
#include <QStorageInfo>

#include <algorithm>
#include <unistd.h>

namespace {

// "key value" or "key: value unit" lines, as /proc and the GPU driver write them.
QHash<QByteArray, quint64> fields(const QByteArray &text) {
    QHash<QByteArray, quint64> found;
    for (const QByteArray &line : text.split('\n')) {
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() < 2)
            continue;
        QByteArray key = parts[0];
        if (key.endsWith(':'))
            key.chop(1);
        quint64 value = parts[1].toULongLong();
        if (parts.size() > 2 && parts[2] == "kB")
            value *= 1024;
        else if (parts.size() > 2 && parts[2] == "KiB")
            value *= 1024;
        else if (parts.size() > 2 && parts[2] == "MiB")
            value *= 1024 * 1024;
        found.insert(key, value);
    }
    return found;
}

double percent(double part, double whole) {
    return whole > 0 ? std::clamp(100.0 * part / whole, 0.0, 100.0) : 0;
}

// A counter that went backwards (a driver reload, a reused pid) counts as idle.
quint64 since(quint64 now, quint64 before) {
    return now > before ? now - before : 0;
}

// The middle sensor of a group: the hottest alone reads high.
double typical(const QHash<QString, double> &temperatures, const QString &prefix) {
    QList<double> values;
    for (auto it = temperatures.begin(); it != temperatures.end(); ++it)
        if (it.key().startsWith(prefix))
            values << it.value();
    if (values.isEmpty())
        return -1;
    std::sort(values.begin(), values.end());
    return (values[(values.size() - 1) / 2] + values[values.size() / 2]) / 2;
}

double hottest(const QHash<QString, double> &temperatures, const QString &prefix) {
    double value = -1;
    for (auto it = temperatures.begin(); it != temperatures.end(); ++it)
        if (it.key().startsWith(prefix))
            value = std::max(value, it.value());
    return value;
}

} // namespace

Sampler::Sampler(const QString &root, long pageSize, long ticksPerSecond)
    : m_root(root.endsWith('/') ? root : root + '/'),
      m_pageSize(pageSize > 0 ? pageSize : sysconf(_SC_PAGESIZE)),
      m_ticks(ticksPerSecond > 0 ? ticksPerSecond : sysconf(_SC_CLK_TCK)) {}

QByteArray Sampler::read(const QString &path) const {
    QFile file(m_root + path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// hwmon numbers change between boots, so chips are found by name.
QString Sampler::findHwmon(const QString &name) const {
    const QString base = "sys/class/hwmon/";
    for (const QString &entry : QDir(m_root + base).entryList({"hwmon*"}, QDir::Dirs))
        if (read(base + entry + "/name").trimmed() == name.toUtf8())
            return base + entry + '/';
    return {};
}

QVariantMap Sampler::sample(double seconds, bool withProcesses) {
    // The SMC's sensors, keyed by the driver's own labels.
    QHash<QString, double> temperatures;
    QVariantList fans;
    const QString smc = findHwmon("macsmc_hwmon");
    if (!smc.isEmpty()) {
        for (const QString &entry : QDir(m_root + smc).entryList({"temp*_label"}, QDir::Files)) {
            const QString input = smc + entry.chopped(6) + "_input";
            const QByteArray value = read(input);
            if (!value.isEmpty())
                temperatures.insert(QString::fromUtf8(read(smc + entry).trimmed()), value.trimmed().toDouble() / 1000);
        }
        for (int i = 1; i <= 4; ++i) {
            const QByteArray value = read(smc + QString("fan%1_input").arg(i));
            if (!value.isEmpty())
                fans << value.trimmed().toInt();
        }
    }

    QVariantMap snapshot;
    snapshot["cpu"] = cpu(temperatures);
    const QVariantMap graphics = gpu();
    QVariantMap withTemperature = graphics;
    withTemperature["temperature"] = typical(temperatures, "GPU ");
    withTemperature["peakTemperature"] = hottest(temperatures, "GPU ");
    snapshot["gpu"] = withTemperature;
    snapshot["memory"] = memory(graphics);
    snapshot["swap"] = swap(seconds);
    snapshot["power"] = power();
    snapshot["neural"] = neural(seconds);
    snapshot["disk"] = disk(seconds);
    snapshot["network"] = network(seconds);

    QVariantList sensors;
    const QList<QPair<QString, QString>> wanted = {
        {"soc", "SoC Die"}, {"gpu", "GPU "}, {"nand", "NAND"}, {"battery", "Battery"},
        {"charger", "Charge Regulator"}, {"wifi", "WiFi"}};
    for (const auto &[id, prefix] : wanted) {
        const double value = hottest(temperatures, prefix);
        if (value >= 0)
            sensors << QVariantMap{{"id", id}, {"value", typical(temperatures, prefix)}, {"peak", value}};
    }
    snapshot["temperatures"] = sensors;
    snapshot["fans"] = fans;

    m_sinceProcesses += seconds;
    if (withProcesses) {
        snapshot["processes"] = processes(m_sinceProcesses);
        m_sinceProcesses = 0;
    }
    return snapshot;
}

QVariantMap Sampler::cpu(const QHash<QString, double> &temperatures) {
    QHash<int, double> load;
    double busySum = 0, totalSum = 0;
    for (const QByteArray &line : read("proc/stat").split('\n')) {
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() < 9 || !parts[0].startsWith("cpu") || parts[0].size() == 3)
            continue;
        const int id = parts[0].mid(3).toInt();
        CpuTimes now;
        // user nice system idle iowait irq softirq steal; guest time is
        // already part of user.
        for (int i = 1; i <= 8; ++i)
            now.total += parts[i].toULongLong();
        now.busy = since(now.total, parts[4].toULongLong() + parts[5].toULongLong());
        if (m_cpu.contains(id)) {
            const quint64 busy = since(now.busy, m_cpu[id].busy);
            const quint64 total = since(now.total, m_cpu[id].total);
            load[id] = percent(busy, total);
            busySum += busy;
            totalSum += total;
        } else {
            load[id] = 0;
        }
        m_cpu[id] = now;
    }

    // Clusters are the cpufreq policies; the scheduler's capacity tells an
    // efficiency core from a performance one.
    const QString base = "sys/devices/system/cpu/";
    QList<int> policies;
    for (const QString &entry : QDir(m_root + base + "cpufreq").entryList({"policy*"}, QDir::Dirs))
        policies << entry.mid(6).toInt();
    std::sort(policies.begin(), policies.end());

    QVariantList clusters;
    int efficiency = 0, performance = 0;
    for (int policy : policies) {
        const QString folder = base + QString("cpufreq/policy%1/").arg(policy);
        QVariantList cores;
        double sum = 0;
        for (const QByteArray &id : read(folder + "related_cpus").simplified().split(' ')) {
            const double value = load.value(id.toInt());
            cores << value;
            sum += value;
        }
        const int capacity = read(base + QString("cpu%1/cpu_capacity").arg(policy)).trimmed().toInt();
        const bool small = capacity > 0 && capacity < 1024;
        const int index = small ? efficiency++ : performance++;
        // The SMC names them E-cluster, P0-cluster, P1-cluster.
        const QString sensor = small ? QString("E-cluster") : QString("P%1-cluster").arg(index);
        clusters << QVariantMap{
            {"efficiency", small},
            {"index", index},
            {"cores", cores},
            {"load", cores.isEmpty() ? 0 : sum / cores.size()},
            {"mhz", read(folder + "scaling_cur_freq").trimmed().toDouble() / 1000},
            {"maxMhz", read(folder + "cpuinfo_max_freq").trimmed().toDouble() / 1000},
            {"temperature", typical(temperatures, sensor)},
            {"peakTemperature", hottest(temperatures, sensor)}};
    }

    const QList<QByteArray> averages = read("proc/loadavg").simplified().split(' ');
    QVariantList loadAverage;
    for (int i = 0; i < 3 && i < averages.size(); ++i)
        loadAverage << averages[i].toDouble();

    return {{"load", percent(busySum, totalSum)},
            {"clusters", clusters},
            {"loadAverage", loadAverage},
            {"uptime", read("proc/uptime").simplified().split(' ').value(0).toDouble()}};
}

QVariantMap Sampler::gpu() const {
    QString device;
    const QString base = "sys/class/drm/";
    for (const QString &entry : QDir(m_root + base).entryList({"card*"}, QDir::Dirs)) {
        const QString candidate = base + entry + "/device/";
        if (QFile::exists(m_root + candidate + "agx_stats")) {
            device = candidate;
            break;
        }
    }
    if (device.isEmpty())
        return {{"present", false}};

    const auto stats = fields(read(device + "agx_stats"));
    const auto held = fields(read(device + "gpu_memory"));
    return {{"present", true},
            {"load", std::min<double>(stats.value("util1"), 100)},
            {"mhz", stats.value("requested_frequency_hz") / 1e6},
            {"pstate", stats.value("pstate")},
            {"watts", stats.value("power_mw") / 1000.0},
            {"memory", double(held.value("user_resident") + held.value("kernel_resident"))},
            {"limit", double(held.value("limit"))},
            {"clientLimit", double(held.value("client_limit"))},
            {"refused", double(held.value("refused"))}};
}

// CPU and GPU share one pool of RAM, so the split is by who holds it now.
// The GPU's buffers can't be reclaimed, so the kernel counts them as used.
QVariantMap Sampler::memory(const QVariantMap &graphics) const {
    const auto info = fields(read("proc/meminfo"));
    const double total = info.value("MemTotal");
    const double available = info.value("MemAvailable");
    const double free = std::min<double>(info.value("MemFree"), available);
    const double used = std::max(total - available, 0.0);
    const double gpu = std::min(graphics.value("memory").toDouble(), used);
    const auto pressure = read("proc/pressure/memory");
    const qsizetype at = pressure.indexOf("avg10=");
    return {{"total", total},
            {"used", used},
            {"gpu", gpu},
            {"cpu", used - gpu},
            {"cache", std::max(available - free, 0.0)},
            {"free", free},
            {"percent", percent(used, total)},
            {"pressure", at < 0 ? -1.0 : pressure.mid(at + 6).split(' ').value(0).toDouble()}};
}

QVariantMap Sampler::swap(double seconds) {
    double total = 0, used = 0;
    QVariantList devices;
    for (const QByteArray &line : read("proc/swaps").split('\n').mid(1)) {
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() < 5)
            continue;
        const double size = parts[2].toDouble() * 1024;
        const double taken = parts[3].toDouble() * 1024;
        total += size;
        used += taken;
        const QString name = QString::fromUtf8(parts[0]).section('/', -1);
        QVariantMap device{{"name", name}, {"total", size}, {"used", taken},
                           {"priority", parts[4].toInt()}, {"original", 0.0}, {"stored", 0.0}};
        if (name.startsWith("zram")) {
            // orig_data_size compr_data_size mem_used_total
            const QList<QByteArray> stat = read("sys/block/" + name + "/mm_stat").simplified().split(' ');
            if (stat.size() >= 3) {
                device["original"] = stat[0].toDouble();
                device["stored"] = stat[2].toDouble();
            }
        }
        devices << device;
    }

    const auto counters = fields(read("proc/vmstat"));
    const quint64 in = counters.value("pswpin"), out = counters.value("pswpout");
    const bool rates = m_haveSwap && seconds > 0;
    const double inRate = rates ? since(in, m_swapIn) * double(m_pageSize) / seconds : 0;
    const double outRate = rates ? since(out, m_swapOut) * double(m_pageSize) / seconds : 0;
    m_swapIn = in;
    m_swapOut = out;
    m_haveSwap = true;

    return {{"total", total}, {"used", used}, {"percent", percent(used, total)},
            {"devices", devices}, {"inRate", inRate}, {"outRate", outRate}};
}

// A figure the machine doesn't report is left out rather than shown as zero.
QVariantMap Sampler::power() const {
    QVariantMap result;
    const QString smc = findHwmon("macsmc_hwmon");
    if (!smc.isEmpty()) {
        const QHash<QByteArray, QString> labels = {{"Total System Power", "system"}, {"AC Input Power", "input"},
                                                   {"Heatpipe Power", "heatpipe"}, {"3.8 V Rail Power", "rail"}};
        for (const QString &entry : QDir(m_root + smc).entryList({"power*_label"}, QDir::Files)) {
            const QString id = labels.value(read(smc + entry).trimmed());
            const QByteArray value = read(smc + entry.chopped(6) + "_input");
            if (!id.isEmpty() && !value.isEmpty())
                result[id] = value.trimmed().toDouble() / 1e6;
        }
    }

    QHash<QByteArray, QByteArray> battery;
    for (const QByteArray &line : read("sys/class/power_supply/macsmc-battery/uevent").split('\n')) {
        const qsizetype at = line.indexOf('=');
        if (at > 0)
            battery.insert(line.left(at).mid(int(qstrlen("POWER_SUPPLY_"))), line.mid(at + 1));
    }
    if (!battery.isEmpty()) {
        const auto number = [&](const char *key, double divisor, const char *as) {
            if (battery.contains(key))
                result[as] = battery.value(key).toDouble() / divisor;
        };
        number("CAPACITY", 1, "percent");
        number("VOLTAGE_NOW", 1e6, "volts");
        number("CYCLE_COUNT", 1, "cycles");
        number("CHARGE_CONTROL_END_THRESHOLD", 1, "chargeLimit");
        number("ENERGY_NOW", 1e6, "energy");
        result["status"] = QString::fromUtf8(battery.value("STATUS"));
        if (battery.contains("POWER_NOW"))
            result["battery"] = std::abs(battery.value("POWER_NOW").toDouble()) / 1e6;
        const double full = battery.value("ENERGY_FULL").toDouble();
        const double design = battery.value("ENERGY_FULL_DESIGN").toDouble();
        if (full > 0 && design > 0)
            result["health"] = 100 * full / design;
        const double draw = result.value("battery").toDouble();
        if (result.value("status") == "Discharging" && draw > 0.5)
            result["hoursLeft"] = result.value("energy").toDouble() / draw;
    }
    return result;
}

QVariantMap Sampler::neural(double seconds) {
    const QString base = "sys/class/accel/";
    for (const QString &entry : QDir(m_root + base).entryList({"accel*"}, QDir::Dirs)) {
        const QByteArray text = read(base + entry + "/device/ane_stats");
        if (text.isEmpty())
            continue;
        const auto stats = fields(text);
        const quint64 busy = stats.value("busy_ns"), jobs = stats.value("jobs");
        const bool rates = m_haveAne && seconds > 0;
        const QVariantMap result{{"present", true},
                                 {"load", rates ? percent(since(busy, m_aneBusy), seconds * 1e9) : 0},
                                 {"jobsPerSecond", rates ? since(jobs, m_aneJobs) / seconds : 0},
                                 {"jobs", double(jobs)}};
        m_aneBusy = busy;
        m_aneJobs = jobs;
        m_haveAne = true;
        return result;
    }
    return {{"present", false}};
}

// The internal SSD. Its wear and health need administrator rights, so they are
// not here.
QVariantMap Sampler::disk(double seconds) {
    // Apple's controller also shows small firmware namespaces; the disk is the
    // largest one.
    const QString base = "sys/block/";
    QString name;
    quint64 sectors = 0;
    for (const QString &entry : QDir(m_root + base).entryList({"nvme*"}, QDir::Dirs)) {
        const quint64 size = read(base + entry + "/size").trimmed().toULongLong();
        if (size > sectors) {
            sectors = size;
            name = entry;
        }
    }
    const QList<QByteArray> stat = read(base + name + "/stat").simplified().split(' ');
    if (name.isEmpty() || stat.size() < 10)
        return {{"present", false}};

    // The kernel counts these in 512-byte sectors, whatever the disk's own are.
    const quint64 readSectors = stat[2].toULongLong(), written = stat[6].toULongLong();
    const quint64 requests = stat[0].toULongLong() + stat[4].toULongLong(), busy = stat[9].toULongLong();
    const bool rates = m_haveDisk && seconds > 0;
    QVariantMap result{
        {"present", true},
        {"model", QString::fromUtf8(read(base + name + "/device/model").trimmed())},
        {"size", sectors * 512.0},
        {"readRate", rates ? since(readSectors, m_diskRead) * 512.0 / seconds : 0},
        {"writeRate", rates ? since(written, m_diskWritten) * 512.0 / seconds : 0},
        {"operations", rates ? since(requests, m_diskRequests) / seconds : 0},
        {"busy", rates ? percent(since(busy, m_diskBusy), seconds * 1000) : 0},
        {"readTotal", readSectors * 512.0},
        {"writtenTotal", written * 512.0}};
    m_diskRead = readSectors;
    m_diskWritten = written;
    m_diskRequests = requests;
    m_diskBusy = busy;
    m_haveDisk = true;

    const QString hwmon = findHwmon("nvme");
    const QByteArray temperature = hwmon.isEmpty() ? QByteArray() : read(hwmon + "temp1_input");
    if (!temperature.isEmpty())
        result["temperature"] = temperature.trimmed().toDouble() / 1000;

    const QStorageInfo volume(m_root);
    if (volume.isValid()) {
        result["volumeSize"] = double(volume.bytesTotal());
        result["volumeUsed"] = double(volume.bytesTotal() - volume.bytesFree());
        result["volumeFree"] = double(volume.bytesAvailable());
    }
    const QByteArray pressure = read("proc/pressure/io");
    const qsizetype at = pressure.indexOf("avg10=");
    if (at >= 0)
        result["pressure"] = pressure.mid(at + 6).split(' ').value(0).toDouble();
    return result;
}

// Only real adapters count: bridges and container links would count the same
// bytes twice.
QVariantMap Sampler::network(double seconds) {
    const QString base = "sys/class/net/";
    double down = 0, up = 0, received = 0, sent = 0;
    QStringList active;
    QString wireless;
    bool present = false;
    for (const QString &name : QDir(m_root + base).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!QFile::exists(m_root + base + name + "/device"))
            continue;
        present = true;
        const quint64 in = read(base + name + "/statistics/rx_bytes").trimmed().toULongLong();
        const quint64 out = read(base + name + "/statistics/tx_bytes").trimmed().toULongLong();
        received += in;
        sent += out;
        if (m_network.contains(name) && seconds > 0) {
            down += since(in, m_network[name].first) / seconds;
            up += since(out, m_network[name].second) / seconds;
        }
        m_network[name] = {in, out};
        if (read(base + name + "/operstate").trimmed() == "up") {
            active << name;
            if (QFile::exists(m_root + base + name + "/wireless") || QFile::exists(m_root + base + name + "/phy80211"))
                wireless = name;
        }
    }
    if (!present)
        return {{"present", false}};

    QVariantMap result{{"present", true}, {"down", down}, {"up", up}, {"received", received},
                       {"sent", sent}, {"interfaces", active.join(", ")}};
    if (wireless.isEmpty())
        return result;

    // /proc/net/wireless: "wlan0: status link level noise ..."
    for (const QByteArray &line : read("proc/net/wireless").split('\n')) {
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() > 3 && parts[0] == wireless.toUtf8() + ':') {
            const double level = QByteArray(parts[3]).replace(".", "").toDouble();
            if (level < 0)
                result["signal"] = level;
        }
    }
    // The network's name and link speed need `iw`, asked every few seconds. A
    // made-up machine in a test is not asked about the real one.
    m_sinceLink += seconds;
    if (m_root == "/" && (m_link.isEmpty() || m_sinceLink >= 5)) {
        m_sinceLink = 0;
        QProcess iw;
        iw.start("iw", {"dev", wireless, "link"});
        if (iw.waitForFinished(500)) {
            m_link.clear();
            for (const QByteArray &line : iw.readAllStandardOutput().split('\n')) {
                const QByteArray text = line.trimmed();
                if (text.startsWith("SSID: "))
                    m_link["ssid"] = QString::fromUtf8(text.mid(6));
                else if (text.startsWith("tx bitrate: "))
                    m_link["linkRate"] = text.mid(12).split(' ').value(0).toDouble();
            }
        }
    }
    result.insert(m_link);
    return result;
}

// Only this user's processes show what they hold on the GPU; the kernel keeps
// other users' file descriptors private.
QVariantList Sampler::processes(double seconds) {
    QList<int> pids;
    for (const QString &entry : QDir(m_root + "proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const int pid = entry.toInt(&number);
        if (number)
            pids << pid;
    }
    // A client shared by several processes (an inherited descriptor) is counted
    // once, for the oldest of them.
    std::sort(pids.begin(), pids.end());

    QSet<QByteArray> clients;
    QHash<int, ProcessTimes> current;
    QVariantList result;
    for (int pid : pids) {
        const QString folder = QString("proc/%1/").arg(pid);
        const QByteArray stat = read(folder + "stat");
        // The name is in parentheses and may itself hold spaces or parentheses.
        const qsizetype open = stat.indexOf('('), close = stat.lastIndexOf(')');
        if (open < 0 || close < open)
            continue;
        const QList<QByteArray> parts = stat.mid(close + 2).split(' ');
        if (parts.size() < 13)
            continue;

        ProcessTimes now;
        now.cpu = parts[11].toULongLong() + parts[12].toULongLong();
        double gpuMemory = 0;

        const QByteArray descriptors = QFile::encodeName(m_root + folder + "fd");
        for (const QString &fd : QDir(m_root + folder + "fd").entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot)) {
            char target[64];
            const ssize_t length = readlink(descriptors + '/' + fd.toLatin1(), target, sizeof target);
            if (length <= 0 || !QByteArray::fromRawData(target, length).startsWith("/dev/dri/"))
                continue;
            const auto info = fields(read(folder + "fdinfo/" + fd));
            if (!info.contains("drm-client-id"))
                continue;
            const QByteArray client = QByteArray::number(info.value("drm-client-id"));
            if (clients.contains(client))
                continue;
            clients.insert(client);
            gpuMemory += info.value("drm-resident-system");
            now.gpu += info.value("drm-engine-vertex") + info.value("drm-engine-fragment") + info.value("drm-engine-compute");
        }

        const double memory = read(folder + "statm").simplified().split(' ').value(1).toDouble() * m_pageSize;
        double cpuLoad = 0, gpuLoad = 0;
        if (seconds > 0 && m_processes.contains(pid)) {
            // As top has it: 100 is one core kept busy.
            cpuLoad = 100.0 * since(now.cpu, m_processes[pid].cpu) / m_ticks / seconds;
            gpuLoad = percent(since(now.gpu, m_processes[pid].gpu), seconds * 1e9);
        }
        current.insert(pid, now);
        // Kernel threads hold no memory and would only pad the list.
        if (memory <= 0 && gpuMemory <= 0 && cpuLoad <= 0)
            continue;
        result << QVariantMap{{"pid", pid},
                              {"name", QString::fromUtf8(stat.mid(open + 1, close - open - 1))},
                              {"cpu", cpuLoad},
                              {"memory", memory},
                              {"gpu", gpuLoad},
                              {"gpuMemory", gpuMemory}};
    }
    m_processes = current;
    return result;
}
