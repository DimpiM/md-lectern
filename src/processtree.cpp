#include "processtree.h"

#include <QDir>
#include <QFile>
#include <cerrno>
#include <cstring>
#include <signal.h>

namespace ProcessTree {

namespace {

// Fields of /proc/<pid>/stat, counted from 1 as in proc(5).
constexpr int PARENT_PID_FIELD = 4;
constexpr int START_TIME_FIELD = 22;
// The fields before these are the pid and the command, which ends at the
// last ')' because a command may itself contain spaces and parentheses.
constexpr int FIRST_FIELD_AFTER_COMMAND = 3;

std::optional<Process> readProcess(qint64 pid) {
    QFile stat(QString("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return std::nullopt;
    return parseStat(stat.readAll());
}

} // namespace

std::optional<Process> parseStat(const QByteArray &statLine) {
    const qsizetype commandEnd = statLine.lastIndexOf(')');
    const qsizetype pidEnd = statLine.indexOf(' ');
    if (commandEnd < 0 || pidEnd < 0)
        return std::nullopt;
    const QList<QByteArray> fields = statLine.mid(commandEnd + 1).simplified().split(' ');
    if (fields.size() <= START_TIME_FIELD - FIRST_FIELD_AFTER_COMMAND)
        return std::nullopt;
    bool pidOk = false, parentOk = false, startOk = false;
    Process process;
    process.pid = statLine.left(pidEnd).toLongLong(&pidOk);
    process.parentPid = fields.at(PARENT_PID_FIELD - FIRST_FIELD_AFTER_COMMAND).toLongLong(&parentOk);
    process.startTime = fields.at(START_TIME_FIELD - FIRST_FIELD_AFTER_COMMAND).toULongLong(&startOk);
    if (!pidOk || !parentOk || !startOk)
        return std::nullopt;
    return process;
}

QList<Process> descendantsIn(const QList<Process> &processes, qint64 root) {
    QList<Process> found;
    QList<qint64> parents{root};
    while (!parents.isEmpty()) {
        const qint64 parent = parents.takeFirst();
        for (const Process &process : processes) {
            if (process.parentPid == parent && process.pid != root && !found.contains(process)) {
                found.append(process);
                parents.append(process.pid);
            }
        }
    }
    return found;
}

QList<Process> descendantsOf(qint64 root) {
    QList<Process> processes;
    const QStringList entries = QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        bool isPid = false;
        const qint64 pid = entry.toLongLong(&isPid);
        if (!isPid)
            continue;
        // A process that ended since the listing has no stat any more.
        if (const std::optional<Process> process = readProcess(pid))
            processes.append(*process);
    }
    return descendantsIn(processes, root);
}

void signalAll(const QList<Process> &processes, int signal) {
    for (const Process &process : processes) {
        const std::optional<Process> current = readProcess(process.pid);
        // A process that ended between the check and the signal is fine.
        if (current && *current == process && ::kill(pid_t(process.pid), signal) != 0 && errno != ESRCH)
            qWarning("ProcessTree: cannot signal %lld: %s", process.pid, strerror(errno));
    }
}

} // namespace ProcessTree
