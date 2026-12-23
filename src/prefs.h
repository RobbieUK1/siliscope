#pragma once

#include <QObject>
#include <QSettings>
#include <QStringList>

// How the user has arranged the window: the panels' order and the zoom. Kept
// between launches.
class Prefs : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList order READ order NOTIFY orderChanged)
    Q_PROPERTY(QStringList openSpecs READ openSpecs NOTIFY openSpecsChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY zoomChanged)
    Q_PROPERTY(bool warnings READ warnings WRITE setWarnings NOTIFY settingsChanged)
    Q_PROPERTY(bool background READ background WRITE setBackground NOTIFY settingsChanged)
    Q_PROPERTY(QString icon READ icon WRITE setIcon NOTIFY settingsChanged)
    Q_PROPERTY(int pressureLimit READ pressureLimit WRITE setPressureLimit NOTIFY settingsChanged)
    Q_PROPERTY(int temperatureLimit READ temperatureLimit WRITE setTemperatureLimit NOTIFY settingsChanged)
    Q_PROPERTY(int diskLimit READ diskLimit WRITE setDiskLimit NOTIFY settingsChanged)

public:
    // Tests pass a file of their own; the default is ~/.config/siliscope.
    explicit Prefs(const QString &path = {}, QObject *parent = nullptr);

    static QStringList panels();
    // The names the icons are installed under; the first is the default.
    static QStringList icons();

    QStringList order() const { return m_order; }
    // The panels whose hardware list is unfolded.
    QStringList openSpecs() const { return m_settings.value("openSpecs").toStringList(); }
    double zoom() const { return m_percent / 100.0; }

    bool warnings() const { return value("warnings", 1) != 0; }
    bool background() const { return value("background", 0) != 0; }
    // Memory pressure in percent, chip temperature in °C, free disk in GiB.
    int pressureLimit() const { return value("pressureLimit", 10); }
    int temperatureLimit() const { return value("temperatureLimit", 95); }
    int diskLimit() const { return value("diskLimit", 10); }
    void setWarnings(bool on) { store("warnings", on); }
    void setBackground(bool on) { store("background", on); }
    void setPressureLimit(int limit) { store("pressureLimit", limit); }
    void setTemperatureLimit(int limit) { store("temperatureLimit", limit); }
    void setDiskLimit(int limit) { store("diskLimit", limit); }
    QString icon() const;
    void setIcon(const QString &icon);
    // Takes in what another copy of Siliscope has saved.
    void sync() { m_settings.sync(); }

    Q_INVOKABLE void move(const QString &panel, int to);
    Q_INVOKABLE void resetOrder();
    Q_INVOKABLE void toggleSpecs(const QString &panel);
    // Folds every list away, or unfolds them all when none is open.
    Q_INVOKABLE void toggleAllSpecs();
    Q_INVOKABLE void zoomIn() { setPercent(m_percent + 10); }
    Q_INVOKABLE void zoomOut() { setPercent(m_percent - 10); }
    Q_INVOKABLE void resetZoom() { setPercent(100); }

signals:
    void orderChanged();
    void openSpecsChanged();
    void zoomChanged();
    void settingsChanged();

private:
    int value(const char *key, int fallback) const { return m_settings.value(key, fallback).toInt(); }
    void store(const char *key, int number);
    void setPercent(int percent);
    void setOpenSpecs(const QStringList &panels);
    void setOrder(const QStringList &order);

    QSettings m_settings;
    QStringList m_order;
    int m_percent = 100;
};
