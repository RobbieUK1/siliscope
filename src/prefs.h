#pragma once

#include <QObject>
#include <QSettings>
#include <QStringList>

// How the user has arranged the window: the panels' order and the zoom. Kept
// between launches.
class Prefs : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList order READ order NOTIFY orderChanged)
    Q_PROPERTY(double zoom READ zoom NOTIFY zoomChanged)

public:
    // Tests pass a file of their own; the default is ~/.config/siliscope.
    explicit Prefs(const QString &path = {}, QObject *parent = nullptr);

    static QStringList panels();

    QStringList order() const { return m_order; }
    double zoom() const { return m_percent / 100.0; }

    Q_INVOKABLE void move(const QString &panel, int to);
    Q_INVOKABLE void resetOrder();
    Q_INVOKABLE void zoomIn() { setPercent(m_percent + 10); }
    Q_INVOKABLE void zoomOut() { setPercent(m_percent - 10); }
    Q_INVOKABLE void resetZoom() { setPercent(100); }

signals:
    void orderChanged();
    void zoomChanged();

private:
    void setPercent(int percent);
    void setOrder(const QStringList &order);

    QSettings m_settings;
    QStringList m_order;
    int m_percent = 100;
};
