#include "prefs.h"

#include <QStandardPaths>

#include <algorithm>

Prefs::Prefs(const QString &path, QObject *parent)
    : QObject(parent),
      m_settings(path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                      + "/siliscope/siliscope.conf"
                                : path,
                 QSettings::IniFormat) {
    // A saved order may be from another version: unknown panels are dropped,
    // and new ones go on the end.
    for (const QString &panel : m_settings.value("order").toStringList())
        if (panels().contains(panel) && !m_order.contains(panel))
            m_order << panel;
    for (const QString &panel : panels())
        if (!m_order.contains(panel))
            m_order << panel;
    m_percent = std::clamp(m_settings.value("zoom", 100).toInt(), 60, 250);
}

QStringList Prefs::panels() {
    return {"cpu", "memory", "gpu", "power", "swap", "heat", "processes", "ssd", "network"};
}

QStringList Prefs::icons() {
    return {"siliscope", "siliscope-light", "siliscope-3d"};
}

QString Prefs::icon() const {
    const QString saved = m_settings.value("icon").toString();
    return icons().contains(saved) ? saved : icons().first();
}

void Prefs::setIcon(const QString &icon) {
    if (icon == this->icon() || !icons().contains(icon))
        return;
    m_settings.setValue("icon", icon);
    m_settings.sync();
    emit settingsChanged();
}

void Prefs::move(const QString &panel, int to) {
    const int from = m_order.indexOf(panel);
    to = std::clamp<int>(to, 0, m_order.size() - 1);
    if (from < 0 || from == to)
        return;
    QStringList order = m_order;
    order.move(from, to);
    setOrder(order);
}

void Prefs::resetOrder() {
    if (m_order != panels())
        setOrder(panels());
}

void Prefs::toggleSpecs(const QString &panel) {
    QStringList open = openSpecs();
    if (!open.removeOne(panel))
        open << panel;
    setOpenSpecs(open);
}

void Prefs::toggleAllSpecs() {
    setOpenSpecs(openSpecs().isEmpty() ? QStringList{"cpu", "memory", "gpu", "ssd"} : QStringList());
}

void Prefs::setOpenSpecs(const QStringList &panels) {
    m_settings.setValue("openSpecs", panels);
    emit openSpecsChanged();
}

void Prefs::setOrder(const QStringList &order) {
    m_order = order;
    m_settings.setValue("order", m_order);
    emit orderChanged();
}

void Prefs::store(const char *key, int number) {
    m_settings.setValue(key, number);
    m_settings.sync();
    emit settingsChanged();
}

void Prefs::setPercent(int percent) {
    percent = std::clamp(percent, 60, 250);
    if (percent == m_percent)
        return;
    m_percent = percent;
    m_settings.setValue("zoom", m_percent);
    emit zoomChanged();
}
