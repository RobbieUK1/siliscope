#include "backend.h"
#include "hardware.h"
#include "process.h"

#include <algorithm>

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

void Backend::apply(const QVariantMap &snapshot) {
    m_data = snapshot;
    const bool listed = m_data.contains("processes");
    if (listed)
        m_allProcesses = m_data.take("processes").toList();

    const QVariantMap memory = m_data["memory"].toMap();
    const double total = memory["total"].toDouble();
    remember("cpu", m_data["cpu"].toMap()["load"].toDouble());
    remember("gpu", m_data["gpu"].toMap()["load"].toDouble());
    remember("memory", memory["percent"].toDouble());
    remember("gpuMemory", total > 0 ? 100 * memory["gpu"].toDouble() / total : 0);
    remember("swap", m_data["swap"].toMap()["percent"].toDouble());
    remember("power", m_data["power"].toMap()["system"].toDouble());

    remember("diskRead", m_data["disk"].toMap()["readRate"].toDouble());
    remember("diskWrite", m_data["disk"].toMap()["writeRate"].toDouble());

    emit dataChanged();
    if (listed)
        emit processesChanged();
}

void Backend::remember(const QString &key, double value) {
    QVariantList values = m_history[key].toList();
    values << value;
    while (values.size() > HistoryLength)
        values.removeFirst();
    m_history[key] = values;
}

QVariantList Backend::processes() const {
    QVariantList sorted = m_allProcesses;
    const QString key = m_sortKey;
    // Ties fall to memory, so an idle list doesn't shuffle between samples.
    std::stable_sort(sorted.begin(), sorted.end(), [&](const QVariant &a, const QVariant &b) {
        const QVariantMap left = a.toMap(), right = b.toMap();
        const double x = left[key].toDouble(), y = right[key].toDouble();
        return x != y ? x > y : left["memory"].toDouble() > right["memory"].toDouble();
    });
    return sorted.mid(0, 10);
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

void Backend::setSortKey(const QString &key) {
    static const QStringList keys{"cpu", "memory", "gpu", "gpuMemory"};
    if (key == m_sortKey || !keys.contains(key))
        return;
    m_sortKey = key;
    emit processesChanged();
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
