#include "backend.h"
#include "hardware.h"
#include "process.h"

#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

const std::array<const char *, Backend::Series> Backend::SeriesNames{
    "cpu", "gpu", "memory", "gpuMemory", "swap", "power", "diskRead", "diskWrite", "netDown", "netUp", "temperature"};

Backend::Backend(const QString &root, QObject *parent)
    : QObject(parent), m_root(root), m_sampler(std::make_unique<Sampler>(root)) {
    m_hardware = readHardware(root);
    m_worker.moveToThread(&m_thread);
    m_timer.setInterval(m_interval);
    connect(&m_timer, &QTimer::timeout, this, &Backend::request);
}

Backend::~Backend() {
    m_thread.quit();
    m_thread.wait();
}

// A monitor has no events to wait for: the kernel's counters have to be read
// on a clock. Pausing stops it.
void Backend::start() {
    m_thread.start();
    m_timer.start();
    request();
}

void Backend::request() {
    // A slow read is skipped over rather than queued up behind.
    if (m_busy)
        return;
    m_busy = true;
    const double seconds = m_clock.isValid() ? m_clock.restart() / 1000.0 : 0;
    if (!m_clock.isValid())
        m_clock.start();
    // Walking every process is the costly read, so it runs every other second.
    m_sinceProcesses += seconds;
    const bool withProcesses = seconds == 0 || m_sinceProcesses >= 1.9;
    if (withProcesses)
        m_sinceProcesses = 0;
    QMetaObject::invokeMethod(&m_worker, [this, seconds, withProcesses] {
        const QVariantMap snapshot = m_sampler->sample(seconds, withProcesses);
        QMetaObject::invokeMethod(this, [this, snapshot] {
            m_busy = false;
            if (!m_paused)
                apply(snapshot);
        });
    });
}

void Backend::apply(const QVariantMap &snapshot, qint64 milliseconds) {
    const qint64 now = milliseconds < 0 ? QDateTime::currentMSecsSinceEpoch() : milliseconds;
    m_data = snapshot;
    const bool listed = m_data.contains("processes");
    if (listed)
        m_allProcesses = m_data.take("processes").toList();

    const QVariantMap memory = m_data["memory"].toMap();
    const double total = memory["total"].toDouble();
    const auto figure = [&](const char *part, const char *key) { return m_data[part].toMap()[key].toDouble(); };
    double chip = 0;
    for (const QVariant &sensor : m_data["temperatures"].toList())
        if (sensor.toMap()["id"] == "soc")
            chip = sensor.toMap()["peak"].toDouble();
    m_points << Point{now,
                      {figure("cpu", "load"), figure("gpu", "load"), memory["percent"].toDouble(),
                       total > 0 ? 100 * memory["gpu"].toDouble() / total : 0, figure("swap", "percent"),
                       figure("power", "system"), figure("disk", "readRate"), figure("disk", "writeRate"),
                       figure("network", "down"), figure("network", "up"), chip}};
    while (m_points.first().at < now - Kept)
        m_points.removeFirst();

    emit dataChanged();
    emit historyChanged();
    if (listed)
        emit processesChanged();
}

// The chosen range cut into the graph's points, each the average of what fell
// in it. A stretch with nothing sampled (paused, asleep) is left empty.
QVariantMap Backend::history() const {
    if (m_points.isEmpty())
        return {};
    const double slot = m_range * 1000.0 / HistoryLength;
    const qint64 end = m_points.last().at;
    std::array<std::array<double, Series>, HistoryLength> sums{};
    std::array<int, HistoryLength> counts{};
    int oldest = 0;
    for (auto it = m_points.crbegin(); it != m_points.crend(); ++it) {
        const int age = int((end - it->at) / slot);
        if (age >= HistoryLength)
            break;
        for (int i = 0; i < Series; ++i)
            sums[age][i] += it->values[i];
        ++counts[age];
        oldest = std::max(oldest, age);
    }

    // Sampling slower than the points are spaced leaves some empty in between;
    // those repeat the value before, up to two samples' worth.
    const int reach = int(std::max(2.0 * m_interval, 2000.0) / slot);
    QVariantMap result;
    for (int i = 0; i < Series; ++i) {
        QVariantList values;
        double last = 0;
        int empty = 0;
        for (int age = oldest; age >= 0; --age) {
            if (counts[age]) {
                last = sums[age][i] / counts[age];
                empty = 0;
                values << last;
            } else if (++empty <= reach) {
                values << last;
            } else {
                values << QVariant::fromValue(nullptr);
            }
        }
        result[SeriesNames[i]] = values;
    }
    return result;
}

void Backend::nextRange() {
    m_range = m_range == 120 ? 900 : m_range == 900 ? 3600 : 120;
    emit historyChanged();
}

QString Backend::exportHistory(const QString &folder) const {
    if (m_points.isEmpty())
        return {};
    const QString target = folder.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : folder;
    if (!QDir().mkpath(target))
        return {};
    const QString stem = target + "/siliscope-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    QString path = stem + ".csv";
    for (int i = 2; QFile::exists(path); ++i)
        path = stem + QString("-%1.csv").arg(i);

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write("time,cpu_percent,gpu_percent,memory_percent,gpu_memory_percent,swap_percent,system_watts,"
               "disk_read_bytes_per_s,disk_write_bytes_per_s,download_bytes_per_s,upload_bytes_per_s,chip_peak_celsius\n");
    for (const Point &point : m_points) {
        QByteArray line = QDateTime::fromMSecsSinceEpoch(point.at).toString(Qt::ISODateWithMs).toLatin1();
        for (double value : point.values)
            line += ',' + QByteArray::number(value, 'f', 2);
        file.write(line + '\n');
    }
    return file.commit() ? path : QString();
}

// The processes that match the search, one row each or one per program.
QVariantList Backend::rows() const {
    QVariantList rows;
    QHash<QString, int> at;
    for (const QVariant &each : m_allProcesses) {
        QVariantMap row = each.toMap();
        if (!m_filter.isEmpty() && !row["name"].toString().contains(m_filter, Qt::CaseInsensitive))
            continue;
        row["count"] = 1;
        const QString name = row["name"].toString();
        if (!m_grouped || !at.contains(name)) {
            at.insert(name, rows.size());
            rows << row;
            continue;
        }
        QVariantMap sum = rows[at[name]].toMap();
        for (const char *key : {"cpu", "memory", "gpu", "gpuMemory", "count"})
            sum[key] = sum[key].toDouble() + row[key].toDouble();
        rows[at[name]] = sum;
    }
    return rows;
}

QVariantList Backend::processes() const {
    QVariantList sorted = rows();
    const QString key = m_sortKey;
    // Ties fall to memory, so an idle list doesn't shuffle between samples.
    std::stable_sort(sorted.begin(), sorted.end(), [&](const QVariant &a, const QVariant &b) {
        const QVariantMap left = a.toMap(), right = b.toMap();
        const double x = left[key].toDouble(), y = right[key].toDouble();
        return x != y ? x > y : left["memory"].toDouble() > right["memory"].toDouble();
    });
    return sorted.mid(0, m_shown);
}

void Backend::setSortKey(const QString &key) {
    static const QStringList keys{"cpu", "memory", "gpu", "gpuMemory"};
    if (key == m_sortKey || !keys.contains(key))
        return;
    m_sortKey = key;
    emit processesChanged();
}

void Backend::setFilter(const QString &filter) {
    if (filter == m_filter)
        return;
    m_filter = filter;
    emit processesChanged();
}

void Backend::setGrouped(bool grouped) {
    if (grouped == m_grouped)
        return;
    m_grouped = grouped;
    emit processesChanged();
}

// 10, 30, 100, and back.
void Backend::showMore() {
    m_shown = m_shown == 10 ? 30 : m_shown == 30 ? 100 : 10;
    emit processesChanged();
}

QVariantMap Backend::process(int pid) const {
    for (const QVariant &row : m_allProcesses)
        if (row.toMap()["pid"].toInt() == pid)
            return row.toMap();
    return {};
}

QVariantMap Backend::processDetails(int pid) const {
    return Process::details(m_root, pid);
}

QString Backend::endProcess(int pid, const QString &started, bool force) const {
    return Process::end(m_root, pid, started, force);
}

void Backend::togglePause() {
    m_paused = !m_paused;
    if (m_paused) {
        m_timer.stop();
    } else if (m_thread.isRunning()) {
        m_timer.start();
        request();
    }
    emit pausedChanged();
}

void Backend::step(int by) {
    static const QList<int> steps{500, 1000, 2000, 5000};
    const int at = std::clamp<int>(steps.indexOf(m_interval) + by, 0, steps.size() - 1);
    if (steps[at] == m_interval)
        return;
    m_interval = steps[at];
    m_timer.setInterval(m_interval);
    emit intervalChanged();
}
