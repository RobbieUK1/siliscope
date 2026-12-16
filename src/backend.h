#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QVariantMap>

#include <array>
#include <memory>

#include "sampler.h"

// The app's state: the latest snapshot, its recent history, how often to take
// another, and which processes to list. Sampling runs on its own thread.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap data READ data NOTIFY dataChanged)
    Q_PROPERTY(QVariantMap history READ history NOTIFY historyChanged)
    Q_PROPERTY(int range READ range NOTIFY historyChanged)
    Q_PROPERTY(QVariantList processes READ processes NOTIFY processesChanged)
    Q_PROPERTY(int matching READ matching NOTIFY processesChanged)
    Q_PROPERTY(QString sortKey READ sortKey WRITE setSortKey NOTIFY processesChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY processesChanged)
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY processesChanged)
    Q_PROPERTY(int shown READ shown NOTIFY processesChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(int interval READ interval NOTIFY intervalChanged)
    Q_PROPERTY(QVariantMap hardware READ hardware CONSTANT)

public:
    // Points across a graph, and how much is kept for export.
    static constexpr int HistoryLength = 120;
    static constexpr qint64 Kept = 3600 * 1000;

    explicit Backend(const QString &root = "/", QObject *parent = nullptr);
    ~Backend() override;

    QVariantMap data() const { return m_data; }
    QVariantMap history() const;
    int range() const { return m_range; }
    QVariantList processes() const;
    int matching() const { return rows().size(); }
    QString sortKey() const { return m_sortKey; }
    void setSortKey(const QString &key);
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    bool grouped() const { return m_grouped; }
    void setGrouped(bool grouped);
    int shown() const { return m_shown; }
    bool paused() const { return m_paused; }
    int interval() const { return m_interval; }
    QVariantMap hardware() const { return m_hardware; }

    void start();
    void apply(const QVariantMap &snapshot, qint64 milliseconds = -1);

    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void faster() { step(-1); }
    Q_INVOKABLE void slower() { step(1); }
    Q_INVOKABLE void nextRange();
    Q_INVOKABLE void showMore();
    // Writes what is kept as CSV into `folder` (Downloads by default) and
    // returns the file's path, or "" if it couldn't be written.
    Q_INVOKABLE QString exportHistory(const QString &folder = {}) const;
    // The last sample's row for a process, and everything else about it.
    Q_INVOKABLE QVariantMap process(int pid) const;
    Q_INVOKABLE QVariantMap processDetails(int pid) const;
    Q_INVOKABLE QString endProcess(int pid, const QString &started, bool force) const;

signals:
    void dataChanged();
    void historyChanged();
    void processesChanged();
    void pausedChanged();
    void intervalChanged();

private:
    static constexpr int Series = 11;
    static const std::array<const char *, Series> SeriesNames;
    struct Point {
        qint64 at;
        std::array<double, Series> values;
    };

    void request();
    void step(int by);
    QVariantList rows() const;

    QString m_root;
    std::unique_ptr<Sampler> m_sampler;
    QThread m_thread;
    QObject m_worker;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QVariantMap m_data, m_hardware;
    QList<Point> m_points;
    QVariantList m_allProcesses;
    QString m_sortKey = "cpu";
    QString m_filter;
    bool m_grouped = false;
    int m_shown = 10;
    int m_range = 120;
    bool m_paused = false;
    bool m_busy = false;
    int m_interval = 1000;
    double m_sinceProcesses = 0;
};
