#pragma once

#include <QString>
#include <QVariantMap>

#include <functional>

// One process, read when the user asks about it, and the two ways to end it.
namespace Process {

// Empty when the process has gone. `started` identifies this process: the
// kernel reuses numbers, so a signal is only sent while it still matches.
QVariantMap details(const QString &root, int pid);

using Signal = std::function<int(int pid, int signal)>;

// "" when the signal was sent, "gone" when the process no longer exists, and
// "denied" when it may not be signalled. `force` is SIGKILL, else SIGTERM.
QString end(const QString &root, int pid, const QString &started, bool force, const Signal &send = {});

} // namespace Process
