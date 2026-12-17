#pragma once

#include <QString>
#include <QVariantMap>

#include <functional>

// One process, read when the user asks about it, and the two ways to end it.
namespace Process {

// Empty when the process has gone. `started` identifies this process: the
// kernel reuses numbers, so a signal is only sent to the process it matches.
QVariantMap details(const QString &root, int pid);

// Sends to a pidfd, which stays with one process, rather than to its number.
using Signal = std::function<int(int handle, int signal)>;

// "" when the signal was sent, "gone" when the process no longer exists, and
// "denied" when it may not be signalled. `force` is SIGKILL, else SIGTERM.
QString end(const QString &root, int pid, const QString &started, bool force, const Signal &send = {});

} // namespace Process
