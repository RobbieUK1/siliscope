#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>

extern "C" {
#include <sys/pidfd.h>
}

#include "alerts.h"
#include "backend.h"
#include "desktop.h"
#include "hardware.h"
#include "prefs.h"
#include "process.h"
#include "sampler.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A made-up M1-like machine with two clusters, a GPU and one busy process.
// Keeps the desktop entry of the machine running the tests out of reach.
struct DataFolders {
    const QByteArray home = qgetenv("XDG_DATA_HOME"), everyone = qgetenv("XDG_DATA_DIRS");
    explicit DataFolders(const QString &root) {
        qputenv("XDG_DATA_HOME", root.toUtf8() + "/home");
        qputenv("XDG_DATA_DIRS", root.toUtf8() + "/usr");
    }
    ~DataFolders() {
        home.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", home);
        everyone.isNull() ? qunsetenv("XDG_DATA_DIRS") : qputenv("XDG_DATA_DIRS", everyone);
    }
};

bool put(const QString &root, const QString &path, const QByteArray &contents) {
    return QDir().mkpath(QFileInfo(root + '/' + path).absolutePath()) && write(root + '/' + path, contents);
}

void machine(const QString &root, int step) {
    const QByteArray n = QByteArray::number(step);
    put(root, "proc/stat", "cpu  0 0 0 0 0 0 0 0\n"
        "cpu0 " + QByteArray::number(100 + 25 * step) + " 0 0 " + QByteArray::number(100 + 75 * step) + " 0 0 0 0\n"
        "cpu1 100 0 0 " + QByteArray::number(100 + 100 * step) + " 0 0 0 0\n");
    for (int i = 0; i < 2; ++i) {
        const QString policy = QString("sys/devices/system/cpu/cpufreq/policy%1/").arg(i);
        put(root, policy + "related_cpus", QByteArray::number(i) + "\n");
        put(root, policy + "scaling_cur_freq", "2064000\n");
        put(root, QString("sys/devices/system/cpu/cpu%1/cpu_capacity").arg(i), i ? "1024\n" : "456\n");
    }
    put(root, "proc/meminfo", "MemTotal: 1000 kB\nMemFree: 100 kB\nMemAvailable: 400 kB\n");
    put(root, "proc/swaps", "Filename Type Size Used Priority\n/dev/zram0 partition 800 200 100\n");
    put(root, "sys/block/zram0/mm_stat", "4096 1000 2048 0 0\n");
    put(root, "proc/vmstat", "pswpin " + QByteArray::number(10 * step) + "\npswpout 0\n");
    put(root, "sys/class/drm/card1/device/agx_stats", "util1 42\npower_mw 1500\nrequested_frequency_hz 388800000\n");
    put(root, "sys/class/drm/card1/device/gpu_memory", "user_resident 204800\nkernel_resident 0\nlimit 500000\n");
    put(root, "sys/class/hwmon/hwmon2/name", "macsmc_hwmon\n");
    put(root, "sys/class/hwmon/hwmon2/power1_label", "Total System Power\n");
    put(root, "sys/class/hwmon/hwmon2/power1_input", "26500000\n");
    put(root, "sys/class/hwmon/hwmon2/temp1_label", "P0-cluster Tp00\n");
    put(root, "sys/class/hwmon/hwmon2/temp1_input", "61000\n");
    put(root, "sys/class/power_supply/macsmc-battery/uevent",
        "POWER_SUPPLY_STATUS=Discharging\nPOWER_SUPPLY_POWER_NOW=-10000000\nPOWER_SUPPLY_ENERGY_NOW=50000000\n"
        "POWER_SUPPLY_ENERGY_FULL=80000000\nPOWER_SUPPLY_ENERGY_FULL_DESIGN=100000000\n");
    put(root, "sys/class/accel/accel0/device/ane_stats", "busy_ns " + QByteArray::number(500000000LL * step) + "\njobs " + n + "\n");
    put(root, "sys/block/nvme0n1/size", "2000000\n");
    put(root, "sys/block/nvme0n2/size", "8\n");
    put(root, "sys/block/nvme0n1/stat", QByteArray::number(10 * step) + " 0 " + QByteArray::number(2048 * step)
        + " 0 " + QByteArray::number(5 * step) + " 0 " + QByteArray::number(4096 * step) + " 0 0 "
        + QByteArray::number(250 * step) + " 0\n");
    // A Wi-Fi adapter, and a container bridge that must not be counted.
    put(root, "sys/class/net/wlan0/device/uevent", "");
    put(root, "sys/class/net/wlan0/wireless/uevent", "");
    put(root, "sys/class/net/wlan0/operstate", "up\n");
    put(root, "sys/class/net/wlan0/statistics/rx_bytes", QByteArray::number(1000 * step) + "\n");
    put(root, "sys/class/net/wlan0/statistics/tx_bytes", QByteArray::number(500 * step) + "\n");
    put(root, "sys/class/net/docker0/operstate", "up\n");
    put(root, "sys/class/net/docker0/statistics/rx_bytes", QByteArray::number(9000 * step) + "\n");
    put(root, "proc/net/wireless", "Inter-| x\n face | y\n wlan0: 0000 70. -42. -256 0 0 0 0 0 0\n");
    // Two processes sharing one GPU client: it counts once, for the older.
    for (int pid : {10, 11}) {
        const QString folder = QString("proc/%1/").arg(pid);
        put(root, folder + "stat", QByteArray::number(pid) + " (a (b) c) S 1 1 1 0 -1 0 0 0 0 0 "
            + QByteArray::number(pid == 10 ? 50 * step : 0) + " 0 0 0\n");
        put(root, folder + "statm", "100 3 0 0 0 0 0\n");
        put(root, folder + "fdinfo/4", "drm-client-id:\t7\ndrm-resident-system:\t8192\ndrm-engine-compute:\t"
            + QByteArray::number(250000000LL * step) + " ns\n");
        QDir().mkpath(root + '/' + folder + "fd");
        QFile::link("/dev/dri/renderD128", root + '/' + folder + "fd/4");
    }
}

} // namespace

class SiliscopeTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void samplerReadsTheMachine() {
        QTemporaryDir dir;
        Sampler sampler(dir.path(), 4096, 100);
        machine(dir.path(), 0);
        sampler.sample(0);
        machine(dir.path(), 1);
        const QVariantMap data = sampler.sample(1);

        const QVariantMap cpu = data["cpu"].toMap();
        QCOMPARE(cpu["load"].toDouble(), 12.5);
        const QVariantList clusters = cpu["clusters"].toList();
        QCOMPARE(clusters.size(), 2);
        QVERIFY(clusters[0].toMap()["efficiency"].toBool());
        QCOMPARE(clusters[0].toMap()["load"].toDouble(), 25.0);
        QCOMPARE(clusters[1].toMap()["temperature"].toDouble(), 61.0);

        const QVariantMap memory = data["memory"].toMap();
        QCOMPARE(memory["used"].toDouble(), 600 * 1024.0);
        QCOMPARE(memory["gpu"].toDouble(), 204800.0);
        QCOMPARE(memory["cpu"].toDouble(), 400 * 1024.0);
        QCOMPARE(memory["cache"].toDouble(), 300 * 1024.0);

        const QVariantMap swap = data["swap"].toMap();
        QCOMPARE(swap["percent"].toDouble(), 25.0);
        QCOMPARE(swap["inRate"].toDouble(), 40960.0);
        QCOMPARE(swap["devices"].toList()[0].toMap()["stored"].toDouble(), 2048.0);

        QCOMPARE(data["gpu"].toMap()["load"].toDouble(), 42.0);
        QCOMPARE(data["gpu"].toMap()["watts"].toDouble(), 1.5);
        QCOMPARE(data["neural"].toMap()["load"].toDouble(), 50.0);

        const QVariantMap network = data["network"].toMap();
        QCOMPARE(network["down"].toDouble(), 1000.0);
        QCOMPARE(network["up"].toDouble(), 500.0);
        QCOMPARE(network["signal"].toDouble(), -42.0);
        QCOMPARE(network["interfaces"].toString(), QString("wlan0"));
        QVERIFY(!network.contains("ssid"));

        const QVariantMap disk = data["disk"].toMap();
        QCOMPARE(disk["size"].toDouble(), 2000000 * 512.0);
        QCOMPARE(disk["readRate"].toDouble(), 1048576.0);
        QCOMPARE(disk["writeRate"].toDouble(), 2097152.0);
        QCOMPARE(disk["operations"].toDouble(), 15.0);
        QCOMPARE(disk["busy"].toDouble(), 25.0);

        const QVariantMap power = data["power"].toMap();
        QCOMPARE(power["system"].toDouble(), 26.5);
        QCOMPARE(power["battery"].toDouble(), 10.0);
        QCOMPARE(power["hoursLeft"].toDouble(), 5.0);
        QCOMPARE(power["health"].toDouble(), 80.0);
        QVERIFY(!power.contains("input"));

        const QVariantList processes = data["processes"].toList();
        QCOMPARE(processes.size(), 2);
        const QVariantMap first = processes[0].toMap(), second = processes[1].toMap();
        QCOMPARE(first["name"].toString(), QString("a (b) c"));
        QCOMPARE(first["cpu"].toDouble(), 50.0);
        QCOMPARE(first["gpu"].toDouble(), 25.0);
        QCOMPARE(first["gpuMemory"].toDouble(), 8192.0);
        QCOMPARE(first["memory"].toDouble(), 3 * 4096.0);
        QCOMPARE(second["gpuMemory"].toDouble(), 0.0);
    }

    void samplerCopesWithNothingThere() {
        QTemporaryDir dir;
        Sampler sampler(dir.path());
        const QVariantMap data = sampler.sample(1);
        QVERIFY(!data["gpu"].toMap()["present"].toBool());
        QVERIFY(!data["neural"].toMap()["present"].toBool());
        QVERIFY(data["power"].toMap().isEmpty());
        QCOMPARE(data["memory"].toMap()["percent"].toDouble(), 0.0);
    }

    void backendSortsSearchesAndGroups() {
        Backend backend("/nowhere");
        const QVariantList processes{
            QVariantMap{{"pid", 1}, {"name", "busy"}, {"cpu", 90.0}, {"memory", 1.0}},
            QVariantMap{{"pid", 2}, {"name", "Web"}, {"cpu", 1.0}, {"memory", 6.0}},
            QVariantMap{{"pid", 3}, {"name", "Web"}, {"cpu", 2.0}, {"memory", 5.0}}};
        backend.apply({{"processes", processes}});
        QCOMPARE(backend.processes()[0].toMap()["name"].toString(), QString("busy"));
        backend.setSortKey("memory");
        QCOMPARE(backend.processes()[0].toMap()["memory"].toDouble(), 6.0);
        backend.setSortKey("nonsense");
        QCOMPARE(backend.sortKey(), QString("memory"));
        backend.setGrouped(true);
        QCOMPARE(backend.matching(), 2);
        QCOMPARE(backend.processes()[0].toMap()["memory"].toDouble(), 11.0);
        QCOMPARE(backend.processes()[0].toMap()["count"].toInt(), 2);
        backend.setFilter("we");
        QCOMPARE(backend.matching(), 1);
        // A snapshot without processes keeps the last list.
        backend.apply({});
        QCOMPARE(backend.matching(), 1);

        QVariantList many;
        for (int i = 0; i < 150; ++i)
            many << QVariantMap{{"pid", i}, {"name", QString::number(i)}};
        backend.setFilter("");
        backend.apply({{"processes", many}});
        QList<int> sizes{int(backend.processes().size())};
        for (int i = 0; i < 3; ++i) {
            backend.showMore();
            sizes << int(backend.processes().size());
        }
        QCOMPARE(sizes, (QList<int>{10, 30, 100, 10}));
    }

    void backendKeepsAnHourAndExportsIt() {
        Backend backend("/nowhere");
        QVERIFY(backend.history().isEmpty());
        QCOMPARE(backend.exportHistory("/tmp"), QString());
        const auto load = [](double value) {
            return QVariantMap{{"cpu", QVariantMap{{"load", value}}}};
        };
        backend.apply(load(10), 0);
        backend.apply(load(20), 1000);
        QCOMPARE(backend.history()["cpu"].toList(), (QVariantList{10.0, 20.0}));
        // A long gap (paused, asleep) is left empty rather than joined up.
        backend.apply(load(30), 60000);
        const QVariantList gapped = backend.history()["cpu"].toList();
        QCOMPARE(gapped.size(), 61);
        QCOMPARE(gapped.last().toDouble(), 30.0);
        QVERIFY(gapped[30].isNull() || gapped[30].metaType().id() == QMetaType::Nullptr);

        for (int i = 61; i <= 4000; ++i)
            backend.apply(load(50), i * 1000);
        QCOMPARE(backend.history()["cpu"].toList().size(), Backend::HistoryLength);
        backend.nextRange();
        backend.nextRange();
        QCOMPARE(backend.range(), 3600);
        QCOMPARE(backend.history()["cpu"].toList().size(), Backend::HistoryLength);

        QTemporaryDir dir;
        const QString path = backend.exportHistory(dir.path());
        QVERIFY(path.startsWith(dir.path()));
        // The header, and the hour that is kept: 3601 one-second samples.
        QCOMPARE(lines(path), 3602);
        QVERIFY(backend.exportHistory(dir.path()) != path);
    }

    void alertsSpeakOnceAfterALimitHolds() {
        QTemporaryDir dir;
        Prefs prefs(dir.filePath("siliscope.conf"));
        QStringList sent;
        Alerts alerts(&prefs, [&](const QString &title, const QString &) { sent << title; });
        const QVariantMap hot{{"temperatures", QVariantList{QVariantMap{{"id", "soc"}, {"peak", 99.0}}}}};
        const QVariantMap cool{{"temperatures", QVariantList{QVariantMap{{"id", "soc"}, {"peak", 50.0}}}}};

        alerts.check(hot, 0);
        QCOMPARE(sent.size(), 0);
        alerts.check(hot, 6000);
        alerts.check(hot, 9000);
        QCOMPARE(sent.size(), 1);
        // Flapping within ten minutes stays quiet; later it speaks again.
        alerts.check(cool, 10000);
        alerts.check(hot, 11000);
        alerts.check(hot, 20000);
        QCOMPARE(sent.size(), 1);
        alerts.check(hot, 700000);
        QCOMPARE(sent.size(), 2);

        const QVariantMap full{{"disk", QVariantMap{{"volumeFree", 1e9}}}, {"memory", QVariantMap{{"pressure", 50.0}}}};
        prefs.setWarnings(false);
        alerts.check(full, 800000);
        alerts.check(full, 900000);
        QCOMPARE(sent.size(), 2);
        prefs.setWarnings(true);
        alerts.check(full, 900000);
        alerts.check(full, 906000);
        QCOMPARE(sent.size(), 4);
        // A machine that reports nothing raises nothing.
        alerts.check({}, 2000000);
        alerts.check({}, 2006000);
        QCOMPARE(sent.size(), 4);
    }

    void desktopChangesOnlyWhatItIsAskedTo() {
        QTemporaryDir dir;
        QList<QStringList> ran;
        QVERIFY(put(dir.path(), "omarchy/shell.json",
                    R"({"bar":{"layout":{"right":[{"id":"other"},{"id":"robbie.siliscope","show":"memory"}]}}})"));
        Desktop desktop(dir.path(), [&](const QString &program, const QStringList &arguments) {
            ran << (QStringList{program} + arguments);
        });
        // A single figure, as versions before 0.8 saved it.
        QCOMPARE(desktop.barFigures(), QStringList{"memory"});
        QVERIFY(ran.isEmpty());
        desktop.showInBar("rm -rf", true);
        desktop.showInBar("cpu,gpu", true);
        desktop.showInBar("memory", false); // the last one stays
        QCOMPARE(desktop.barFigures(), QStringList{"memory"});
        // Ticks in quick succession are saved once, in the order made.
        desktop.showInBar("netDown", true);
        desktop.showInBar("gpu", true);
        desktop.showInBar("memory", false);
        QCOMPARE(desktop.barFigures(), (QStringList{"netDown", "gpu"}));
        QTRY_COMPARE(ran.size(), 1);
        QCOMPARE(ran[0], (QStringList{"omarchy", "bar", "set", "robbie.siliscope", "show", "netDown,gpu"}));
        QVERIFY(put(dir.path(), "omarchy/shell.json",
                    R"({"bar":{"layout":{"right":[{"id":"robbie.siliscope","show":"diskRead, bogus,cpu,cpu"}]}}})"));
        desktop.readBarFigures();
        QCOMPARE(desktop.barFigures(), (QStringList{"diskRead", "cpu"}));
        QVERIFY(desktop.together());
        desktop.setTogether(false);
        QCOMPARE(ran.last(), (QStringList{"omarchy", "bar", "set", "robbie.siliscope", "together", "false", "--json"}));
        QVERIFY(put(dir.path(), "omarchy/shell.json",
                    R"({"bar":{"layout":{"right":[{"id":"robbie.siliscope","show":"diskRead,cpu","together":true}]}}})"));
        desktop.readBarFigures();
        QVERIFY(desktop.together());

        QVERIFY(desktop.onBar());
        desktop.setOnBar(false);
        QCOMPARE(ran.last(), (QStringList{"omarchy", "plugin", "disable", "robbie.siliscope"}));
        desktop.setOnBar(true);
        QCOMPARE(ran.last(), (QStringList{"omarchy", "bar", "put", "robbie.siliscope", "--section", "right"}));

        desktop.setBackground(true);
        const QString unit = dir.filePath("systemd/user/siliscope-watch.service");
        QVERIFY(QFile::exists(unit));
        QVERIFY(ran.last().last().contains("enable --now siliscope-watch.service"));
        desktop.setBackground(false);
        QCOMPARE(ran.last(), (QStringList{"systemctl", "--user", "disable", "--now", "siliscope-watch.service"}));
    }

    void iconGoesIntoTheUsersDesktopEntry() {
        QTemporaryDir dir;
        const DataFolders folders(dir.path());
        const auto read = [&](const QString &path) {
            QFile file(dir.filePath(path));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const QString own = "home/applications/siliscope.desktop";
        Desktop desktop(dir.path(), [](const QString &, const QStringList &) {});
        // Run from build/, with nothing installed.
        desktop.setIcon("siliscope-3d");
        QVERIFY(!QFile::exists(dir.filePath(own)));

        const QByteArray entry = "[Desktop Entry]\nName=Siliscope\nIcon=siliscope\nTerminal=false\n";
        QVERIFY(put(dir.path(), "usr/applications/siliscope.desktop", entry));
        desktop.setIcon("siliscope");
        QVERIFY(!QFile::exists(dir.filePath(own)));
        desktop.setIcon("siliscope-light");
        QCOMPARE(read(own), QByteArray(entry).replace("Icon=siliscope", "Icon=siliscope-light"));
        QCOMPARE(read("usr/applications/siliscope.desktop"), entry);
        desktop.setIcon("siliscope");
        QCOMPARE(read(own), entry);

        Prefs prefs(dir.filePath("siliscope.conf"));
        QCOMPARE(prefs.icon(), QString("siliscope"));
        prefs.setIcon("../../etc");
        QCOMPARE(prefs.icon(), QString("siliscope"));
        prefs.setIcon("siliscope-3d");
        QCOMPARE(Prefs(dir.filePath("siliscope.conf")).icon(), QString("siliscope-3d"));
        for (const QString &icon : Prefs::icons())
            QVERIFY2(!QImage(":/icons/" + icon).isNull(), qPrintable(icon));
    }

    void backendSamplesOnItsOwnThread() {
        QTemporaryDir dir;
        machine(dir.path(), 0);
        Backend backend(dir.path());
        backend.start();
        QTRY_COMPARE(backend.data()["gpu"].toMap()["load"].toDouble(), 42.0);
        QCOMPARE(backend.processes().size(), 2);
    }

    void prefsRememberTheArrangement() {
        QTemporaryDir dir;
        const QString path = dir.filePath("siliscope.conf");
        {
            Prefs prefs(path);
            QCOMPARE(prefs.order(), Prefs::panels());
            prefs.move("gpu", 0);
            prefs.move("nonsense", 0);
            prefs.zoomIn();
            for (int i = 0; i < 40; ++i)
                prefs.zoomIn();
            QCOMPARE(prefs.zoom(), 2.5);
            prefs.resetZoom();
            prefs.zoomOut();
            prefs.toggleSpecs("ssd");
        }
        Prefs again(path);
        QCOMPARE(again.openSpecs(), QStringList("ssd"));
        again.toggleSpecs("ssd");
        QVERIFY(again.openSpecs().isEmpty());
        QCOMPARE(again.order().first(), QString("gpu"));
        QCOMPARE(again.zoom(), 0.9);
        again.resetOrder();
        QCOMPARE(again.order(), Prefs::panels());

        QVERIFY(write(dir.filePath("old.conf"), "[General]\norder=swap, gone, swap\nzoom=9000\n"));
        Prefs old(dir.filePath("old.conf"));
        QCOMPARE(old.order().first(), QString("swap"));
        QCOMPARE(old.order().size(), Prefs::panels().size());
        QCOMPARE(old.zoom(), 2.5);
    }

    void processIsEndedOnlyWhileItIsTheSameOne() {
        QProcess child;
        child.start("sleep", {"30"});
        QVERIFY(child.waitForStarted());
        const int pid = int(child.processId());
        const QVariantMap info = Process::details("/", pid);
        QCOMPARE(info["name"].toString(), QString("sleep"));
        QVERIFY(info["command"].toString().endsWith("sleep 30"));
        QVERIFY(info["own"].toBool());
        QVERIFY(info["memory"].toDouble() > 0);

        const QString started = info["started"].toString();
        int sent = 0;
        const Process::Signal record = [&](int, int signal) { sent = signal; return 0; };
        QCOMPARE(Process::end("/", pid, "1", true, record), QString("gone"));
        QCOMPARE(Process::end("/", 1, started, true, record), QString("denied"));
        QCOMPARE(Process::end("/", -1, started, true, record), QString("denied"));
        QCOMPARE(sent, 0);
        QCOMPARE(Process::end("/", pid, started, true, record), QString());
        QCOMPARE(sent, int(SIGKILL));

        // A process that ends after it was checked is gone, and the signal
        // can't reach whatever has its number next.
        QProcess brief;
        brief.start("sleep", {"60"});
        QVERIFY(brief.waitForStarted());
        const int briefPid = int(brief.processId());
        const Process::Signal late = [&](int handle, int signal) {
            brief.kill();
            brief.waitForFinished();
            return pidfd_send_signal(handle, signal, nullptr, 0);
        };
        QCOMPARE(Process::end("/", briefPid, Process::details("/", briefPid)["started"].toString(), true, late),
                 QString("gone"));

        // For real: asked to quit, it does.
        QCOMPARE(Process::end("/", pid, started, false), QString());
        QVERIFY(child.waitForFinished());
        QCOMPARE(child.exitStatus(), QProcess::CrashExit);
        QVERIFY(Process::details("/", pid).isEmpty());
    }

    void hardwareIsReadFromTheMachine() {
        QTemporaryDir dir;
        machine(dir.path(), 0);
        put(dir.path(), "proc/device-tree/compatible", QByteArray("apple,j316c\0apple,t6001\0apple,arm-platform\0", 43));
        put(dir.path(), "sys/devices/system/cpu/cpu0/cache/index0/level", "2\n");
        put(dir.path(), "sys/devices/system/cpu/cpu0/cache/index0/size", "4096K\n");
        put(dir.path(), "sys/devices/system/cpu/cpu0/cache/index0/shared_cpu_list", "0\n");
        const QVariantMap hardware = readHardware(dir.path());
        QCOMPARE(hardware["chip"].toMap()["name"].toString(), QString("Apple M1 Max"));
        QCOMPARE(hardware["memory"].toMap()["bandwidth"].toInt(), 400);
        const QVariantMap cpu = hardware["cpu"].toMap();
        QCOMPARE(cpu["cores"].toInt(), 2);
        const QVariantList kinds = cpu["kinds"].toList();
        QVERIFY(!kinds[0].toMap()["efficiency"].toBool());
        QCOMPARE(kinds[1].toMap()["l2"].toDouble(), 4096 * 1024.0);
        QCOMPARE(hardware["disk"].toMap()["size"].toDouble(), 2000000 * 512.0);
        // A made-up machine has no GPU to ask.
        QVERIFY(!hardware["gpu"].toMap().contains("cores"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void widgetReadsItsFigures() {
        // The widget itself needs the shell; what it works out does not.
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQml\nimport \"Figures.js\" as F\nQtObject { function run(code) { return JSON.stringify(eval(code)) } }",
                          QUrl::fromLocalFile(QFINDTESTDATA("../widget/Figures.js")));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        const auto run = [&](const QString &code) {
            QVariant result;
            QMetaObject::invokeMethod(object.data(), "run", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, code));
            return result.toString();
        };
        QCOMPARE(run("F.chosen('temperature')"), QString(R"(["temperature"])"));
        QCOMPARE(run("F.chosen('netUp, bogus,cpu,netUp')"), QString(R"(["netUp","cpu"])"));
        QCOMPARE(run("F.chosen(undefined)"), QString(R"(["cpu"])"));
        QCOMPARE(run("F.toggled(['cpu'], 'gpu')"), QString(R"(["cpu","gpu"])"));
        QCOMPARE(run("F.toggled(['cpu', 'gpu'], 'cpu')"), QString(R"(["gpu"])"));
        QCOMPARE(run("F.toggled(['cpu'], 'cpu')"), QString(R"(["cpu"])"));
        QCOMPARE(run("F.groups(['netUp', 'cpu', 'netDown', 'gpu'], true)"), QString(R"([["netUp","netDown"],["cpu"],["gpu"]])"));
        QCOMPARE(run("F.groups(['netUp', 'cpu', 'netDown'], false)"), QString(R"([["netUp"],["cpu"],["netDown"]])"));
        QCOMPARE(run("F.groups(['cpu', 'netUp'], true)"), QString(R"([["cpu"],["netUp"]])"));
        QCOMPARE(run("F.rateUnit(0)"), QString(R"({"letter":"K","size":1024,"decimals":0})"));
        QCOMPARE(run("F.rateUnit(1020 * 1024).letter"), QString(R"("M")"));
        QCOMPARE(run("F.rateUnit(340 * 1048576)"), QString(R"({"letter":"M","size":1048576,"decimals":0})"));
        // Container links are not among the named adapters.
        const QString dev = "'Inter-|\\n face |\\n wlan0: 1000 1 0 0 0 0 0 0 500 1 0 0 0 0 0 0\\ndocker0: 9 0 0 0 0 0 0 0 9 0'";
        QCOMPARE(run("F.adapters(" + dev + ", ['wlan0'])"), QString(R"({"wlan0":[1000,500]})"));
        // An adapter that has just come, and one whose count started again.
        QCOMPARE(run("F.moved({a: [10, 10], b: [50, 50]}, {a: [30, 15], b: [0, 60], c: [99, 99]})"), QString("[20,15]"));
        QCOMPARE(run("F.sectors(' 10 0 4 0 5 0 6 0 0 1 0\\n')"), QString("[2048,3072]"));
        // The app and the widget offer the same figures.
        QStringList offered;
        const auto names = QJsonDocument::fromJson(run("F.all").toUtf8()).array();
        QTemporaryDir dir;
        Desktop desktop(dir.path(), [](const QString &, const QStringList &) {});
        for (const QJsonValue &name : names) {
            desktop.showInBar(name.toString(), true);
            offered << name.toString();
        }
        QCOMPARE(desktop.barFigures(), offered);
    }

    void gpuCoresLightUpInProportion() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("theme", &theme);
        QQmlComponent component(&engine, QUrl("qrc:/GpuCores.qml"));
        // A 24-core and a 32-core M1 Max, an M1, and an Ultra of 80 cores.
        for (const QVariantList &clusters : {QVariantList{6, 6, 6, 6}, QVariantList{8, 8, 8, 8}, QVariantList{8},
                                            QVariantList{10, 10, 10, 10, 10, 10, 10, 10}, QVariantList{7, 5}}) {
            QScopedPointer<QObject> made(component.createWithInitialProperties(
                {{"clusters", clusters}, {"load", 50}, {"width", 360}}));
            auto *meter = qobject_cast<QQuickItem *>(made.data());
            QVERIFY2(meter, qPrintable(component.errorString()));
            int cores = 0;
            for (const QVariant &count : clusters)
                cores += count.toInt();
            const auto lit = [&] {
                int squares = 0, on = 0;
                for (int c = 0; c < clusters.size(); ++c) {
                    auto *cluster = item(meter, QString("cluster%1").arg(c));
                    for (int i = 0; cluster && i < clusters[c].toInt(); ++i) {
                        auto *core = item(cluster, QString("core%1").arg(i));
                        squares += core != nullptr;
                        on += core && core->property("load").toDouble() == 100;
                    }
                }
                return squares == cores ? on : -1;
            };
            QCOMPARE(lit(), cores / 2);
            meter->setProperty("load", 0);
            QCOMPARE(lit(), 0);
            // The driver's figure can run past 100.
            meter->setProperty("load", 130);
            QCOMPARE(lit(), cores);
            // It fits the panel.
            QVERIFY(meter->childrenRect().width() <= 360);
        }
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        const DataFolders folders(dir.path());
        QVERIFY(put(dir.path(), "home/applications/siliscope.desktop", "[Desktop Entry]\nIcon=siliscope\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        machine(dir.path(), 0);
        Sampler sampler(dir.path());
        Backend backend(dir.path());

        Prefs prefs(dir.filePath("siliscope.conf"));

        Desktop desktop(dir.path(), [](const QString &, const QStringList &) {});

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("prefs", &prefs);
        engine.rootContext()->setContextProperty("desktop", &desktop);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        backend.apply(sampler.sample(0));
        auto *gpuLoad = item(window->contentItem(), "gpuLoad");
        QVERIFY(gpuLoad);
        QCOMPARE(gpuLoad->property("text").toString(), QString("42%"));
        QCOMPARE(item(window->contentItem(), "systemPower")->property("text").toString(), QString("26.5 W"));
        QTRY_VERIFY(item(window->contentItem(), "process1"));

        // Each CPU core's square carries its own load; with no core layout to
        // go by, the GPU's squares stay away.
        machine(dir.path(), 1);
        backend.apply(sampler.sample(1));
        auto *efficiency = item(window->contentItem(), "cpuCores0");
        auto *performance = item(window->contentItem(), "cpuCores1");
        QVERIFY(efficiency && performance);
        QCOMPARE(item(efficiency, "core0")->property("load").toDouble(), 25.0);
        QCOMPARE(item(performance, "core0")->property("load").toDouble(), 0.0);
        QVERIFY(!item(window->contentItem(), "cluster0"));

        auto *status = item(window->contentItem(), "status");
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(backend.paused());
        QVERIFY(status->property("text").toString().startsWith("Paused"));
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(!backend.paused());
        QTest::keyClick(window, '-');
        QCOMPARE(backend.interval(), 2000);
        QTest::keyClick(window, '+');
        QCOMPARE(backend.interval(), 1000);
        QTest::keyClick(window, Qt::Key_M);
        QCOMPARE(backend.sortKey(), QString("memory"));

        // Drag the GPU panel by its title onto the CPU panel.
        auto *gpu = item(window->contentItem(), "panel-gpu");
        auto *cpu = item(window->contentItem(), "panel-cpu");
        QVERIFY(gpu && cpu);
        QTRY_VERIFY(gpu->x() > cpu->x() || gpu->y() > cpu->y());
        const QPoint from = gpu->mapToScene(QPointF(40, 20)).toPoint();
        const QPoint to = cpu->mapToScene(QPointF(40, 20)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i)
            QTest::mouseMove(window, from + (to - from) * i / 10);
        QTest::mouseRelease(window, Qt::LeftButton, {}, to);
        QCOMPARE(prefs.order().first(), QString("gpu"));
        QTRY_COMPARE(gpu->position(), QPointF(0, 0));
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(prefs.order(), Prefs::panels());

        // The panels fill columns of one width without overlapping, and the
        // window's width decides how many columns there are.
        auto *board = item(window->contentItem(), "board");
        QVERIFY(board);
        const auto packed = [&](int columns) {
            QList<QRectF> placed;
            QSet<int> lefts;
            for (const QString &key : Prefs::panels()) {
                auto *panel = item(board, "panel-" + key);
                const QRectF at(panel->position(), panel->size());
                if (qAbs(at.width() - (board->width() - 12 * (columns - 1)) / columns) > 0.5
                    || at.height() < panel->implicitHeight() || at.right() > board->width() + 0.5)
                    return false;
                for (const QRectF &other : placed)
                    if (at.intersects(other))
                        return false;
                placed << at;
                lefts << qRound(at.x());
            }
            return lefts.size() == columns;
        };
        for (const auto &[width, columns] : {std::pair{420, 1}, {800, 2}, {1700, 4}, {1280, 3}}) {
            window->resize(width, 900);
            QTRY_VERIFY2(packed(columns), qPrintable(QString("%1 wide").arg(width)));
        }
        // With room to spare, the graphs grow into it.
        window->resize(1700, 1400);
        QTRY_VERIFY(cpu->height() > cpu->implicitHeight() + 20);
        window->resize(1280, 900);
        QTRY_VERIFY(packed(3));

        // Right to left, the first panel starts on the right.
        board->setProperty("mirrored", true);
        QTRY_VERIFY(cpu->x() > board->width() / 2 && packed(3));
        board->setProperty("mirrored", false);
        QTRY_COMPARE(cpu->x(), 0.0);

        // The hardware lists unfold one by one with a click, or all with D.
        auto *driveSpecs = item(window->contentItem(), "specs-ssd");
        QVERIFY(driveSpecs);
        QTest::keyClick(window, Qt::Key_D);
        QCOMPARE(prefs.openSpecs().size(), 4);
        QTRY_VERIFY(packed(3));
        QTest::keyClick(window, Qt::Key_D);
        QVERIFY(prefs.openSpecs().isEmpty());

        auto *zoomed = item(window->contentItem(), "zoomed");
        QVERIFY(zoomed);
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        QCOMPARE(prefs.zoom(), 1.1);
        QCOMPARE(zoomed->scale(), 1.1);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(prefs.zoom(), 0.9);
        // The plain keys still change the sampling speed, not the size.
        QCOMPARE(backend.interval(), 1000);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(prefs.zoom(), 1.0);

        // Picking a process shows it; ending it asks first, and Escape is "no".
        auto *popup = window->findChild<QObject *>("processPopup");
        QVERIFY(popup);
        QTest::keyClick(window, Qt::Key_J);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(popup->property("opened").toBool());
        QCOMPARE(popup->property("pid").toInt(), backend.processes()[0].toMap()["pid"].toInt());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());

        // Through the popup itself, on a process of the test's own. Escape
        // leaves it running; S then Enter ends it.
        QProcess child;
        child.start("sleep", {"30"});
        QVERIFY(child.waitForStarted());
        const int pid = int(child.processId());
        const QDir real("/");
        Backend live(real.path());
        engine.rootContext()->setContextProperty("backend", &live);
        const auto show = [&] {
            QMetaObject::invokeMethod(popup, "show", Q_ARG(QVariant, pid));
            QTRY_VERIFY(popup->property("opened").toBool());
        };
        show();
        QTest::keyClick(window, Qt::Key_S);
        QCOMPARE(popup->property("asking").toString(), QString("stop"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(child.state(), QProcess::Running);
        show();
        // Enter alone does nothing: there is no question yet.
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(child.state(), QProcess::Running);
        QTest::keyClick(window, Qt::Key_S);
        QTest::keyClick(window, Qt::Key_Return);
        // It may already have gone, which waitForFinished() reports as false.
        QTRY_COMPARE(child.state(), QProcess::NotRunning);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        engine.rootContext()->setContextProperty("backend", &backend);

        // Typing in the search takes plain keys as letters, not commands.
        auto *search = item(window->contentItem(), "search");
        QVERIFY(search);
        QTest::keyClick(window, '/');
        QTRY_VERIFY(search->hasActiveFocus());
        for (const char letter : {'a', 'q', 'h'})
            QTest::keyClick(window, letter);
        QCOMPARE(backend.filter(), QString("aqh"));
        QVERIFY(!backend.grouped());
        QCOMPARE(backend.range(), 120);
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(backend.filter(), QString());
        QVERIFY(!search->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_H);
        QCOMPARE(backend.range(), 900);
        QTest::keyClick(window, Qt::Key_A);
        QVERIFY(backend.grouped());
        QTest::keyClick(window, Qt::Key_A);

        auto *settings = window->findChild<QObject *>("settings");
        QVERIFY(settings);
        QTest::keyClick(window, ',');
        QTRY_VERIFY(settings->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("visible").toBool());
        // As the bar's Settings entry asks for it.
        desktop.showSettings();
        QTRY_VERIFY(settings->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("visible").toBool());

        // A click elsewhere gives the keys back after the search was clicked.
        auto *board2 = item(window->contentItem(), "board");
        QMetaObject::invokeMethod(window->findChild<QObject *>("page") ? window->findChild<QObject *>("page") : board2, "forceActiveFocus");
        QTest::keyClick(window, '/');
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(window->width() / 2, 8));
        QVERIFY2(!search->hasActiveFocus(), "the search kept the keyboard");
        QTest::keyClick(window, ',');
        QTRY_VERIFY(settings->property("opened").toBool());
        // In a short window the popup stays inside it.
        window->resize(1200, 420);
        auto *panel = settings->property("background").value<QQuickItem *>();
        QTRY_VERIFY(panel->mapRectToScene(panel->boundingRect()).bottom() <= window->height());
        QVERIFY(panel->mapRectToScene(panel->boundingRect()).top() >= 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("visible").toBool());
        window->resize(1280, 900);

        // And there is a way in with the mouse alone.
        auto *gear = item(window->contentItem(), "openSettings");
        QVERIFY(gear);
        QTest::mouseClick(window, Qt::LeftButton, {}, gear->mapToScene(QPointF(gear->width() / 2, gear->height() / 2)).toPoint());
        QTRY_VERIFY(settings->property("opened").toBool());
        // Clicking an icon saves it and puts it in the desktop entry.
        window->resize(1280, 1300);
        auto *light = item(panel->window()->contentItem(), "icon-siliscope-light");
        QVERIFY(light);
        QTRY_VERIFY(panel->mapRectToScene(panel->boundingRect()).contains(light->mapRectToScene(light->boundingRect()))
                    && panel->height() > 900);
        QTest::mouseClick(window, Qt::LeftButton, {}, light->mapToScene(QPointF(light->width() / 2, light->height() / 2)).toPoint());
        QCOMPARE(prefs.icon(), QString("siliscope-light"));
        QTRY_VERIFY(light->property("chosen").toBool());
        QFile entry(dir.filePath("home/applications/siliscope.desktop"));
        QVERIFY(entry.open(QIODevice::ReadOnly));
        QVERIFY(entry.readAll().contains("Icon=siliscope-light\n"));
        window->resize(1280, 900);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("visible").toBool());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(SiliscopeTests)
#include "siliscope_tests.moc"
