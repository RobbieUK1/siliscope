#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QVariantMap>

#include <memory>

#include "sampler.h"

// The app's state: the latest snapshot, its recent history, and how often to
// take another. Sampling runs on its own thread.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap data READ data NOTIFY dataChanged)
    Q_PROPERTY(QVariantMap history READ history NOTIFY dataChanged)
    Q_PROPERTY(QVariantList processes READ processes NOTIFY processesChanged)
    Q_PROPERTY(QString sortKey READ sortKey WRITE setSortKey NOTIFY processesChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(int interval READ interval NOTIFY intervalChanged)
    Q_PROPERTY(QVariantMap hardware READ hardware CONSTANT)

public:
    static constexpr int HistoryLength = 120;

    explicit Backend(const QString &root = "/", QObject *parent = nullptr);
    ~Backend() override;

    QVariantMap data() const { return m_data; }
    QVariantMap history() const { return m_history; }
    QVariantList processes() const;
    QString sortKey() const { return m_sortKey; }
    void setSortKey(const QString &key);
    bool paused() const { return m_paused; }
    int interval() const { return m_interval; }
    QVariantMap hardware() const { return m_hardware; }

    void start();
    void apply(const QVariantMap &snapshot);

    Q_INVOKABLE void togglePause();
    // The last sample's row for a process, and everything else about it.
    Q_INVOKABLE QVariantMap process(int pid) const;
    Q_INVOKABLE QVariantMap processDetails(int pid) const;
    Q_INVOKABLE QString endProcess(int pid, const QString &started, bool force) const;
    Q_INVOKABLE void faster() { step(-1); }
    Q_INVOKABLE void slower() { step(1); }

signals:
    void dataChanged();
    void processesChanged();
    void pausedChanged();
    void intervalChanged();

private:
    void request();
    void step(int by);
    void remember(const QString &key, double value);

    QString m_root;
    std::unique_ptr<Sampler> m_sampler;
    QThread m_thread;
    QObject m_worker;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QVariantMap m_data, m_history, m_hardware;
    QVariantList m_allProcesses;
    QString m_sortKey = "cpu";
    bool m_paused = false;
    bool m_busy = false;
    int m_interval = 1000;
    double m_sinceProcesses = 0;
};
