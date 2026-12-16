#pragma once

#include <QHash>
#include <QObject>
#include <QVariantMap>

#include <functional>

class Prefs;

// Desktop notifications when a figure crosses the user's limit.
class Alerts : public QObject {
    Q_OBJECT

public:
    using Send = std::function<void(const QString &title, const QString &body)>;

    explicit Alerts(Prefs *prefs, Send send = {}, QObject *parent = nullptr);

    // A condition must hold for a few seconds, and is then reported once until
    // it has cleared; a flapping one waits ten minutes before speaking again.
    void check(const QVariantMap &snapshot, qint64 milliseconds);

private:
    struct Condition {
        qint64 since = -1;
        qint64 told = -1;
        bool active = false;
    };
    void judge(const QString &key, bool over, qint64 now, const QString &title, const QString &body);

    Prefs *m_prefs;
    Send m_send;
    QHash<QString, Condition> m_conditions;
};
