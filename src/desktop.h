#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

// What Siliscope changes outside itself, only when the user asks: the
// background watcher's service, the bar widget's setting and the app's icon.
class Desktop : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.RobbieUK1.siliscope")
    Q_PROPERTY(QStringList barFigures READ barFigures NOTIFY barFiguresChanged)
    Q_PROPERTY(bool together READ together WRITE setTogether NOTIFY barFiguresChanged)
    Q_PROPERTY(bool barInstalled READ barInstalled CONSTANT)
    Q_PROPERTY(bool onBar READ onBar NOTIFY barFiguresChanged)

public:
    using Run = std::function<void(const QString &program, const QStringList &arguments)>;

    // Tests pass a temp config directory and record the commands.
    explicit Desktop(const QString &config = {}, Run run = {}, QObject *parent = nullptr);

    static constexpr const char *Widget = "robbie.siliscope";

    // In the order they are shown.
    QStringList barFigures() const { return m_figures; }
    // Whether the bar keeps download and upload side by side.
    bool together() const { return m_together; }
    void setTogether(bool on);
    bool barInstalled() const;

    // The bar's Settings entry reaches a running Siliscope over the session bus.
    static constexpr const char *Service = "io.github.RobbieUK1.siliscope";
    bool listen();
    static bool askForSettings();
    bool onBar() const { return m_onBar; }
    Q_INVOKABLE void setOnBar(bool on);
    Q_INVOKABLE void readBarFigures();
    // Puts a figure at the end, or takes it away; the last one stays.
    Q_INVOKABLE void showInBar(const QString &figure, bool on);
    Q_INVOKABLE void setBackground(bool on);
    // The icon in the launcher and dock, by the name it is installed under.
    Q_INVOKABLE void setIcon(const QString &icon);

public slots:
    Q_SCRIPTABLE void showSettings() { emit settingsWanted(); }

signals:
    void settingsWanted();
    void barFiguresChanged();

private:
    QString m_config;
    Run m_run;
    QStringList m_figures{"cpu"};
    // Several ticks in a row are saved as one, so they can't overtake each other.
    QTimer m_save;
    bool m_onBar = false;
    bool m_together = true;
};
