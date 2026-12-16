#include "desktop.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

namespace {

// The widget's entry in the shell's layout, wherever it sits.
QJsonObject find(const QJsonValue &value, const QString &id) {
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        if (object.value("id").toString() == id)
            return object;
        for (const QJsonValue &child : object)
            if (const QJsonObject found = find(child, id); !found.isEmpty())
                return found;
    }
    for (const QJsonValue &child : value.toArray())
        if (const QJsonObject found = find(child, id); !found.isEmpty())
            return found;
    return {};
}

} // namespace

Desktop::Desktop(const QString &config, Run run, QObject *parent)
    : QObject(parent),
      m_config(config.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) : config),
      m_run(std::move(run)) {
    if (!m_run)
        m_run = [](const QString &program, const QStringList &arguments) {
            QProcess::startDetached(program, arguments);
        };
    readBarFigure();
}

bool Desktop::barInstalled() const {
    return QFile::exists(m_config + "/omarchy/plugins/" + Widget + "/manifest.json");
}

void Desktop::readBarFigure() {
    QFile file(m_config + "/omarchy/shell.json");
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject bar = QJsonDocument::fromJson(file.readAll()).object().value("bar").toObject();
    const QJsonObject entry = find(bar.value("layout"), Widget);
    const QString figure = entry.value("show").toString("cpu");
    if (figure != m_figure || m_onBar == entry.isEmpty()) {
        m_figure = figure;
        m_onBar = !entry.isEmpty();
        emit barFigureChanged();
    }
}

void Desktop::setBarFigure(const QString &figure) {
    static const QStringList figures{"cpu", "temperature", "memory", "power"};
    if (!figures.contains(figure) || figure == m_figure)
        return;
    m_figure = figure;
    m_run("omarchy", {"bar", "set", Widget, "show", figure});
    emit barFigureChanged();
}

void Desktop::setOnBar(bool on) {
    if (on == m_onBar)
        return;
    m_onBar = on;
    if (on)
        m_run("omarchy", {"bar", "put", Widget, "--section", "right"});
    else
        m_run("omarchy", {"plugin", "disable", Widget});
    emit barFigureChanged();
}

void Desktop::setBackground(bool on) {
    const QString folder = m_config + "/systemd/user";
    const QString unit = "siliscope-watch.service";
    if (on) {
        QDir().mkpath(folder);
        QFile file(folder + '/' + unit);
        if (!file.open(QIODevice::WriteOnly))
            return;
        file.write("[Unit]\nDescription=Siliscope warnings\nPartOf=graphical-session.target\n"
                   "After=graphical-session.target\n\n[Service]\nExecStart=\""
                   + QCoreApplication::applicationFilePath().toUtf8()
                   + "\" --watch\nRestart=on-failure\n\n[Install]\nWantedBy=graphical-session.target\n");
        file.close();
        m_run("sh", {"-c", "systemctl --user daemon-reload && systemctl --user enable --now " + unit});
    } else {
        m_run("systemctl", {"--user", "disable", "--now", unit});
    }
}
