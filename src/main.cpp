// siliscope — a live monitor for Apple Silicon machines running Linux.

#include <QDateTime>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "alerts.h"
#include "backend.h"
#include "desktop.h"
#include "prefs.h"
#include "sampler.h"
#include "theme.h"
#include "translator.h"

// `siliscope --watch`: no window, only the warnings, for the background service.
static int watch(int argc, char *argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("siliscope");
    Translator translator;
    app.installTranslator(&translator);
    Prefs prefs;
    Alerts alerts(&prefs);
    Sampler sampler;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        prefs.sync();
        alerts.check(sampler.sample(5, false), QDateTime::currentMSecsSinceEpoch());
    });
    timer.start(5000);
    return app.exec();
}

int main(int argc, char *argv[]) {
    if (argc > 1 && qstrcmp(argv[1], "--watch") == 0)
        return watch(argc, argv);
    // The bar's Settings entry: opens the settings of a Siliscope that is running.
    if (argc > 1 && qstrcmp(argv[1], "--ask-settings") == 0) {
        QCoreApplication app(argc, argv);
        return Desktop::askForSettings() ? 0 : 1;
    }
    QGuiApplication app(argc, argv);
    app.setApplicationName("siliscope");
    app.setApplicationVersion("0.11.1");

    // Matches the window to siliscope.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("siliscope");

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Prefs prefs;
    Backend backend;
    Desktop desktop;
    // Installing a new version puts the default icon back in the desktop entry.
    // With nothing chosen the entry is right as it is, and is left alone.
    if (prefs.icon() != Prefs::icons().first())
        desktop.setIcon(prefs.icon());
    else
        app.setWindowIcon(QIcon::fromTheme("siliscope", QIcon(":/icons/siliscope")));
    Alerts alerts(&prefs);
    // With the background watcher on, it speaks for both of us.
    QObject::connect(&backend, &Backend::dataChanged, &alerts, [&] {
        if (!prefs.background())
            alerts.check(backend.data(), QDateTime::currentMSecsSinceEpoch());
    });
    backend.start();

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("prefs", &prefs);
    engine.rootContext()->setContextProperty("desktop", &desktop);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    desktop.listen();
    if (app.arguments().contains("--settings"))
        desktop.showSettings();

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
