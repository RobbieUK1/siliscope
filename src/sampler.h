#pragma once

#include <QHash>
#include <QString>
#include <QVariantMap>
#include <QVector>

// Reads the kernel's figures for an Apple Silicon Linux machine. Everything is
// read from below `root`, so tests can hand it a made-up machine.
class Sampler {
public:
    explicit Sampler(const QString &root = "/", long pageSize = 0, long ticksPerSecond = 0);

    // One snapshot. Rates cover the `seconds` since the previous call and are
    // zero on the first one. Processes are the costly part, so they are
    // optional and keep their own clock.
    QVariantMap sample(double seconds, bool withProcesses = true);

private:
    struct CpuTimes { quint64 busy = 0, total = 0; };
    struct ProcessTimes { quint64 cpu = 0, gpu = 0; };

    QByteArray read(const QString &path) const;
    QString findHwmon(const QString &name) const;
    QVariantMap cpu(const QHash<QString, double> &temperatures);
    QVariantMap memory(const QVariantMap &gpu) const;
    QVariantMap swap(double seconds);
    QVariantMap gpu() const;
    QVariantMap power() const;
    QVariantMap neural(double seconds);
    QVariantList processes(double seconds);

    QString m_root;
    long m_pageSize;
    long m_ticks;
    QHash<int, CpuTimes> m_cpu;
    QHash<int, ProcessTimes> m_processes;
    quint64 m_swapIn = 0, m_swapOut = 0;
    quint64 m_aneBusy = 0, m_aneJobs = 0;
    bool m_haveSwap = false, m_haveAne = false;
    double m_sinceProcesses = 0;
};
