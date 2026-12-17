#include "desktop.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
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

// The widget's setting: figures separated by commas, as widget/Figures.js
// reads it.
QStringList figuresIn(const QString &setting) {
    static const QStringList known{"cpu", "temperature", "gpu", "memory", "power",
                                   "netDown", "netUp", "diskRead", "diskWrite"};
    static const QRegularExpression separator("[\\s,]+");
    QStringList found;
    for (const QString &name : setting.split(separator, Qt::SkipEmptyParts))
        if (known.contains(name) && !found.contains(name))
            found << name;
    return found;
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
    m_save.setSingleShot(true);
    m_save.setInterval(300);
    connect(&m_save, &QTimer::timeout, this,
            [this] { m_run("omarchy", {"bar", "set", Widget, "show", m_figures.join(',')}); });
    readBarFigures();
}

bool Desktop::barInstalled() const {
    return QFile::exists(m_config + "/omarchy/plugins/" + Widget + "/manifest.json");
}

void Desktop::readBarFigures() {
    if (m_save.isActive())
        return;
    QFile file(m_config + "/omarchy/shell.json");
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject bar = QJsonDocument::fromJson(file.readAll()).object().value("bar").toObject();
    const QJsonObject entry = find(bar.value("layout"), Widget);
    QStringList figures = figuresIn(entry.value("show").toString());
    if (figures.isEmpty())
        figures << "cpu";
    if (figures != m_figures || m_onBar == entry.isEmpty()) {
        m_figures = figures;
        m_onBar = !entry.isEmpty();
        emit barFiguresChanged();
    }
}

void Desktop::showInBar(const QString &figure, bool on) {
    if (figuresIn(figure) != QStringList{figure} || on == m_figures.contains(figure) || (!on && m_figures.size() == 1))
        return;
    if (on)
        m_figures << figure;
    else
        m_figures.removeAll(figure);
    m_save.start();
    emit barFiguresChanged();
}

void Desktop::setOnBar(bool on) {
    if (on == m_onBar)
        return;
    m_onBar = on;
    if (on)
        m_run("omarchy", {"bar", "put", Widget, "--section", "right"});
    else
        m_run("omarchy", {"plugin", "disable", Widget});
    emit barFiguresChanged();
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
