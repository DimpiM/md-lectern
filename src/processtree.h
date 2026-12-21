#pragma once

#include <QByteArray>
#include <QList>
#include <optional>

// The processes a child started, found through /proc. Puppeteer starts
// Chromium in a session of its own, so signalling the child's process group
// misses it; these are the processes to stop when the child can't do it
// itself any more.
namespace ProcessTree {

struct Process {
    qint64 pid = 0;
    qint64 parentPid = 0;
    // Clock ticks after boot. With the pid it names one process, so a pid
    // that was reused in the meantime is never signalled.
    quint64 startTime = 0;

    bool operator==(const Process &other) const { return pid == other.pid && startTime == other.startTime; }
};

// One /proc/<pid>/stat line, or nothing when it doesn't parse.
std::optional<Process> parseStat(const QByteArray &statLine);
// Everything below root, children before their own children.
QList<Process> descendantsIn(const QList<Process> &processes, qint64 root);
// The same, from the running system.
QList<Process> descendantsOf(qint64 root);
// Sends signal to each process that is still the one that was recorded.
void signalAll(const QList<Process> &processes, int signal);

} // namespace ProcessTree
