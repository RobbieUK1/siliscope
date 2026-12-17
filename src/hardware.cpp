#include "hardware.h"

#include <QDir>
#include <QFile>
#include <QStorageInfo>
#include <QSysInfo>
#include <QVariantList>
#include <QtAlgorithms>

#include <algorithm>
#include <unistd.h>

#if __has_include(<drm/asahi_drm.h>)
#include <drm/asahi_drm.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#endif

namespace {

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Device-tree strings are NUL-terminated, several to a property.
QList<QByteArray> strings(const QString &path) {
    QList<QByteArray> found = read(path).split('\0');
    found.removeAll(QByteArray());
    return found;
}

struct Chip {
    const char *code, *name;
    // Apple's published memory figures, only where every variant of the chip
    // shares them.
    const char *memoryType;
    int bandwidth;
};

constexpr Chip chips[] = {
    {"t8103", "Apple M1", "LPDDR4X", 68},       {"t6000", "Apple M1 Pro", "LPDDR5", 200},
    {"t6001", "Apple M1 Max", "LPDDR5", 400},   {"t6002", "Apple M1 Ultra", "LPDDR5", 800},
    {"t8112", "Apple M2", "LPDDR5", 100},       {"t6020", "Apple M2 Pro", "LPDDR5", 200},
    {"t6021", "Apple M2 Max", "LPDDR5", 400},   {"t6022", "Apple M2 Ultra", "LPDDR5", 800},
    {"t8122", "Apple M3", nullptr, 0},          {"t6030", "Apple M3 Pro", nullptr, 0},
    {"t6031", "Apple M3 Max", nullptr, 0},      {"t6034", "Apple M3 Max", nullptr, 0},
    {"t8132", "Apple M4", nullptr, 0},          {"t6040", "Apple M4 Pro", nullptr, 0},
    {"t6041", "Apple M4 Max", nullptr, 0}};

// The GPU driver's own account of its cores, which needs no privileges. The
// request numbers belong to this driver, so it is only sent to it.
void askGpu(const QString &root, QVariantMap &gpu) {
#if __has_include(<drm/asahi_drm.h>)
    for (const QString &node : QDir(root + "sys/class/drm").entryList({"renderD*"}, QDir::Dirs)) {
        const QByteArray uevent = read(root + "sys/class/drm/" + node + "/device/uevent");
        if (!uevent.contains("DRIVER=aurora\n") && !uevent.contains("DRIVER=asahi\n"))
            continue;
        const int fd = open(QFile::encodeName(root + "dev/dri/" + node), O_RDWR | O_CLOEXEC);
        if (fd < 0)
            continue;
        drm_asahi_params_global params{};
        drm_asahi_get_params request{};
        request.pointer = reinterpret_cast<quintptr>(&params);
        request.size = sizeof params;
        if (ioctl(fd, DRM_IOCTL_ASAHI_GET_PARAMS, &request) == 0) {
            int cores = 0;
            QVariantList clusterCores;
            for (quint32 i = 0; i < std::min<quint32>(params.num_clusters_total, DRM_ASAHI_MAX_CLUSTERS); ++i) {
                const int count = int(qPopulationCount(quint64(params.core_masks[i])));
                clusterCores << count;
                cores += count;
            }
            gpu["cores"] = cores;
            gpu["clusterCores"] = clusterCores;
            gpu["clusters"] = params.num_clusters_total;
            gpu["maxMhz"] = params.max_frequency_khz / 1000.0;
        }
        close(fd);
    }
#else
    Q_UNUSED(root) Q_UNUSED(gpu)
#endif
}

QVariantMap processor(const QString &root) {
    // One entry per kind of core, performance cores first.
    const QString base = root + "sys/devices/system/cpu/";
    QMap<int, QVariantMap> kinds;
    int total = 0;
    for (const QString &entry : QDir(base).entryList({"cpu*"}, QDir::Dirs)) {
        bool number = false;
        entry.mid(3).toInt(&number);
        if (!number)
            continue;
        const QString cpu = base + entry + '/';
        const int capacity = read(cpu + "cpu_capacity").trimmed().toInt();
        QVariantMap &kind = kinds[-capacity];
        ++total;
        kind["count"] = kind["count"].toInt() + 1;
        kind["efficiency"] = capacity > 0 && capacity < 1024;
        kind["maxMhz"] = read(cpu + "cpufreq/cpuinfo_max_freq").trimmed().toDouble() / 1000;
        const QList<QByteArray> compatible = strings(cpu + "of_node/compatible");
        if (!compatible.isEmpty()) {
            QString name = QString::fromLatin1(compatible.first()).section(',', 1);
            name[0] = name[0].toUpper();
            kind["name"] = name;
        }
        for (const QString &index : QDir(cpu + "cache").entryList({"index*"}, QDir::Dirs)) {
            const QString cache = cpu + "cache/" + index + '/';
            const double size = read(cache + "size").trimmed().chopped(1).toDouble() * 1024;
            const QByteArray level = read(cache + "level").trimmed(), type = read(cache + "type").trimmed();
            if (level == "1")
                kind[type == "Instruction" ? "l1i" : "l1d"] = size;
            else if (level == "2") {
                // A cluster's cores name the same cache; count each cache once.
                QStringList shared = kind["l2Sharers"].toStringList();
                const QString sharers = QString::fromLatin1(read(cache + "shared_cpu_list").trimmed());
                if (!shared.contains(sharers))
                    shared << sharers;
                kind["l2Sharers"] = shared;
                kind["l2Count"] = shared.size();
                kind["l2"] = size;
            }
        }
    }
    QVariantList list;
    for (const QVariantMap &kind : std::as_const(kinds))
        list << kind;
    return {{"cores", total}, {"kinds", list}, {"architecture", QSysInfo::currentCpuArchitecture()}};
}

QVariantMap drive(const QString &root) {
    QString name;
    quint64 sectors = 0;
    for (const QString &entry : QDir(root + "sys/block").entryList({"nvme*"}, QDir::Dirs)) {
        const quint64 size = read(root + "sys/block/" + entry + "/size").trimmed().toULongLong();
        if (size > sectors) {
            sectors = size;
            name = entry;
        }
    }
    if (name.isEmpty())
        return {};
    const QString disk = root + "sys/block/" + name + '/';
    QVariantMap result{
        {"model", QString::fromUtf8(read(disk + "device/model").trimmed())},
        {"firmware", QString::fromUtf8(read(disk + "device/firmware_rev").trimmed())},
        {"connection", QString::fromLatin1(read(disk + "device/transport").trimmed())},
        {"size", sectors * 512.0},
        {"block", read(disk + "queue/logical_block_size").trimmed().toDouble()},
        {"partitions", int(QDir(disk).entryList({name + "p*"}, QDir::Dirs).size())}};
    const QStorageInfo volume(root);
    if (volume.isValid())
        result["filesystem"] = QString::fromLatin1(volume.fileSystemType());
    // A mapped volume whose id starts CRYPT- sits on an encrypted partition.
    const QString mapped = QString::fromUtf8(volume.device()).section('/', -1);
    for (const QString &entry : QDir(root + "sys/block").entryList({"dm-*"}, QDir::Dirs))
        if (read(root + "sys/block/" + entry + "/dm/name").trimmed() == mapped.toUtf8())
            result["encrypted"] = read(root + "sys/block/" + entry + "/dm/uuid").startsWith("CRYPT-");
    return result;
}

} // namespace

QVariantMap readHardware(const QString &path) {
    const QString root = path.endsWith('/') ? path : path + '/';
    QVariantMap chip, gpu, memory;

    // "apple,t6001" names the chip.
    for (const QByteArray &compatible : strings(root + "proc/device-tree/compatible"))
        for (const Chip &known : chips)
            if (compatible == QByteArray("apple,") + known.code) {
                chip["name"] = known.name;
                if (known.memoryType) {
                    memory["type"] = known.memoryType;
                    memory["bandwidth"] = known.bandwidth;
                }
            }
    const QList<QByteArray> machine = strings(root + "proc/device-tree/model");
    if (!machine.isEmpty())
        chip["machine"] = QString::fromUtf8(machine.first());
    memory["pageSize"] = double(sysconf(_SC_PAGESIZE));

    for (const QString &card : QDir(root + "sys/class/drm").entryList({"card*"}, QDir::Dirs)) {
        const QString device = root + "sys/class/drm/" + card + "/device/";
        for (const QByteArray &compatible : strings(device + "of_node/compatible"))
            if (compatible.startsWith("apple,agx-g") && !gpu.contains("architecture")) {
                gpu["architecture"] = QString::fromLatin1(compatible.mid(int(qstrlen("apple,agx-")))).toUpper();
                for (const QByteArray &line : read(device + "uevent").split('\n'))
                    if (line.startsWith("DRIVER="))
                        gpu["driver"] = QString::fromLatin1(line.mid(7));
            }
    }
    askGpu(root, gpu);

    return {{"chip", chip}, {"cpu", processor(root)}, {"memory", memory}, {"gpu", gpu}, {"disk", drive(root)}};
}
