#pragma once

#include <QObject>
#include <QStringList>

#include <functional>

// What Siliscope changes outside itself, only when the user asks: the
// background watcher's service and the bar widget's setting.
class Desktop : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString barFigure READ barFigure NOTIFY barFigureChanged)
    Q_PROPERTY(bool barInstalled READ barInstalled CONSTANT)
    Q_PROPERTY(bool onBar READ onBar NOTIFY barFigureChanged)

public:
    using Run = std::function<void(const QString &program, const QStringList &arguments)>;

    // Tests pass a temp config directory and record the commands.
    explicit Desktop(const QString &config = {}, Run run = {}, QObject *parent = nullptr);

    static constexpr const char *Widget = "robbie.siliscope";

    QString barFigure() const { return m_figure; }
    bool barInstalled() const;
    bool onBar() const { return m_onBar; }
    Q_INVOKABLE void setOnBar(bool on);
    Q_INVOKABLE void readBarFigure();
    Q_INVOKABLE void setBarFigure(const QString &figure);
    Q_INVOKABLE void setBackground(bool on);

signals:
    void barFigureChanged();

private:
    QString m_config;
    Run m_run;
    QString m_figure = "cpu";
    bool m_onBar = false;
};
