#include "alerts.h"
#include "prefs.h"

#include <QProcess>
#include <QStandardPaths>

namespace {
constexpr qint64 Hold = 5000;
constexpr qint64 Quiet = 10 * 60 * 1000;
}

Alerts::Alerts(Prefs *prefs, Send send, QObject *parent) : QObject(parent), m_prefs(prefs), m_send(std::move(send)) {
    if (!m_send)
        m_send = [](const QString &title, const QString &body) {
            const QString omarchy = QStandardPaths::findExecutable("omarchy-notification-send");
            QProcess::startDetached(omarchy.isEmpty() ? "notify-send" : omarchy, {title, body});
        };
}

void Alerts::judge(const QString &key, bool over, qint64 now, const QString &title, const QString &body) {
    Condition &condition = m_conditions[key];
    if (!over) {
        condition.since = -1;
        condition.active = false;
        return;
    }
    if (condition.since < 0)
        condition.since = now;
    if (condition.active || now - condition.since < Hold || (condition.told >= 0 && now - condition.told < Quiet))
        return;
    condition.active = true;
    condition.told = now;
    m_send(title, body);
}

void Alerts::check(const QVariantMap &snapshot, qint64 now) {
    if (!m_prefs->warnings())
        return;

    const double pressure = snapshot["memory"].toMap().value("pressure", -1).toDouble();
    judge("memory", pressure >= m_prefs->pressureLimit(), now, tr("Memory is running short"),
          tr("Programs are waiting for memory %1% of the time.").arg(qRound(pressure)));

    double chip = -1;
    for (const QVariant &sensor : snapshot["temperatures"].toList())
        if (sensor.toMap()["id"] == "soc")
            chip = sensor.toMap()["peak"].toDouble();
    judge("temperature", chip >= m_prefs->temperatureLimit(), now, tr("The chip is running hot"),
          tr("It has reached %1 °C.").arg(qRound(chip)));

    const QVariantMap disk = snapshot["disk"].toMap();
    const double free = disk.value("volumeFree", -1).toDouble() / (1024.0 * 1024 * 1024);
    judge("disk", free >= 0 && free < m_prefs->diskLimit(), now, tr("The disk is nearly full"),
          tr("%1 GiB is left.").arg(free, 0, 'f', 1));
}
