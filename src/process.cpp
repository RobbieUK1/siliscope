#include "process.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>

#include <cerrno>
#include <csignal>
#include <pwd.h>
#include <unistd.h>

// glibc's header has no C++ guard of its own.
extern "C" {
#include <sys/pidfd.h>
}

namespace {

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The value of a "Key: value" line.
QByteArray line(const QByteArray &text, const QByteArray &key) {
    for (const QByteArray &each : text.split('\n'))
        if (each.startsWith(key + ':'))
            return each.mid(key.size() + 1).simplified();
    return {};
}

// The fields of /proc/pid/stat after the name, which may hold spaces.
QList<QByteArray> statFields(const QByteArray &stat) {
    const qsizetype close = stat.lastIndexOf(')');
    return close < 0 ? QList<QByteArray>() : stat.mid(close + 2).simplified().split(' ');
}

QString name(const QByteArray &stat) {
    const qsizetype open = stat.indexOf('('), close = stat.lastIndexOf(')');
    return open < 0 || close < open ? QString() : QString::fromUtf8(stat.mid(open + 1, close - open - 1));
}

} // namespace

QVariantMap Process::details(const QString &root, int pid) {
    const QString proc = QDir(root).filePath("proc");
    const QString folder = QString("%1/%2/").arg(proc).arg(pid);
    const QByteArray stat = read(folder + "stat");
    const QList<QByteArray> fields = statFields(stat);
    if (fields.size() < 20)
        return {};

    const QByteArray status = read(folder + "status");
    const double ticks = sysconf(_SC_CLK_TCK);
    const int parent = fields[1].toInt();
    const double uptime = read(proc + "/uptime").simplified().split(' ').value(0).toDouble();

    QByteArray command = read(folder + "cmdline");
    command.replace('\0', ' ');

    QVariantMap result{
        {"pid", pid},
        {"name", name(stat)},
        {"state", QString::fromLatin1(fields[0])},
        {"parent", parent},
        {"parentName", name(read(QString("%1/%2/stat").arg(proc).arg(parent)))},
        {"threads", fields[17].toInt()},
        {"nice", fields[16].toInt()},
        {"cpuSeconds", (fields[11].toDouble() + fields[12].toDouble()) / ticks},
        {"runningSeconds", std::max(uptime - fields[19].toDouble() / ticks, 0.0)},
        {"started", QString::fromLatin1(fields[19])},
        {"command", QString::fromUtf8(command.trimmed())},
        {"program", QFileInfo(folder + "exe").symLinkTarget()}};

    const uint uid = line(status, "Uid").split(' ').value(0).toUInt();
    const passwd *user = getpwuid(uid);
    result["user"] = user ? QString::fromLocal8Bit(user->pw_name) : QString::number(uid);
    result["own"] = uid == getuid();

    // Kernel "kB" are 1024 bytes. A kernel thread has none of these.
    for (const auto &[key, as] : {std::pair<const char *, const char *>{"VmRSS", "memory"},
                                  {"VmHWM", "peakMemory"}, {"RssShmem", "shared"}, {"VmSwap", "swapped"}}) {
        const QByteArray value = line(status, key);
        if (!value.isEmpty())
            result[as] = value.split(' ').value(0).toDouble() * 1024;
    }

    // Only the owner may read these two.
    const QByteArray io = read(folder + "io");
    if (!io.isEmpty()) {
        result["diskRead"] = line(io, "read_bytes").toDouble();
        result["diskWritten"] = line(io, "write_bytes").toDouble();
    }
    const QDir descriptors(folder + "fd");
    if (descriptors.isReadable())
        result["openFiles"] = int(descriptors.entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot).size());
    return result;
}

QString Process::end(const QString &root, int pid, const QString &started, bool force, const Signal &send) {
    // 0 and below mean whole groups to kill(), and 1 is the system itself.
    if (pid <= 1)
        return "denied";
    // Held before the check, so both are about the same process. One that still
    // has the start time the user saw had this number when the handle was
    // opened; if it ends now and the number is reused, the signal goes nowhere.
    const int handle = pidfd_open(pid, 0);
    if (handle < 0)
        return errno == ESRCH ? "gone" : "denied";
    const auto close = qScopeGuard([handle] { ::close(handle); });
    const QList<QByteArray> fields =
        statFields(read(QDir(root).filePath(QString("proc/%1/stat").arg(pid))));
    if (fields.size() < 20 || QString::fromLatin1(fields[19]) != started)
        return "gone";
    const int signal = force ? SIGKILL : SIGTERM;
    const int failed = send ? send(handle, signal) : pidfd_send_signal(handle, signal, nullptr, 0);
    if (!failed)
        return "";
    return errno == ESRCH ? "gone" : "denied";
}
