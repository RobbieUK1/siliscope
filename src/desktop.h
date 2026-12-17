#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

// What Siliscope changes outside itself, only when the user asks: the
// background watcher's service and the bar widget's setting.
class Desktop : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList barFigures READ barFigures NOTIFY barFiguresChanged)
    Q_PROPERTY(bool barInstalled READ barInstalled CONSTANT)
    Q_PROPERTY(bool onBar READ onBar NOTIFY barFiguresChanged)

public:
    using Run = std::function<void(const QString &program, const QStringList &arguments)>;

    // Tests pass a temp config directory and record the commands.
    explicit Desktop(const QString &config = {}, Run run = {}, QObject *parent = nullptr);

    static constexpr const char *Widget = "robbie.siliscope";

    // In the order they are shown.
    QStringList barFigures() const { return m_figures; }
    bool barInstalled() const;
    bool onBar() const { return m_onBar; }
    Q_INVOKABLE void setOnBar(bool on);
    Q_INVOKABLE void readBarFigures();
    // Puts a figure at the end, or takes it away; the last one stays.
    Q_INVOKABLE void showInBar(const QString &figure, bool on);
    Q_INVOKABLE void setBackground(bool on);

signals:
    void barFiguresChanged();

private:
    QString m_config;
    Run m_run;
    QStringList m_figures{"cpu"};
    // Several ticks in a row are saved as one, so they can't overtake each other.
    QTimer m_save;
    bool m_onBar = false;
};
