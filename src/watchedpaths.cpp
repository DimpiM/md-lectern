#include "watchedpaths.h"

#include <QFileInfo>

QString WatchedPaths::nearestExisting(const QString &path) {
    QString existing = QFileInfo(path).absoluteFilePath();
    while (!QFileInfo::exists(existing) && existing != "/")
        existing = QFileInfo(existing).absolutePath();
    return existing;
}

void WatchedPaths::watch(QFileSystemWatcher &watcher, const QString &path) {
    if (!watcher.addPath(path))
        qWarning("md-lectern: cannot watch %s, so changes to it are missed", qUtf8Printable(path));
}

void WatchedPaths::watchOnly(QFileSystemWatcher &watcher, QStringList paths) {
    const QStringList watched = watcher.files() + watcher.directories();
    if (!watched.isEmpty())
        watcher.removePaths(watched);
    paths.removeDuplicates();
    for (const QString &path : std::as_const(paths))
        if (QFileInfo::exists(path))
            watch(watcher, path);
}
