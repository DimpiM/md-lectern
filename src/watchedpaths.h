#pragma once

#include <QFileSystemWatcher>
#include <QString>
#include <QStringList>

// What every watcher in the app does to keep following a file that editors,
// theme switches and installers replace, or create only later.
namespace WatchedPaths {

// The path if it exists, else its nearest existing ancestor. Watching that
// folder sees the file (or its folder) appear.
QString nearestExisting(const QString &path);

// Watches the path, and says so in the log when it can't (the inotify limit,
// a permission), since the app then stops following it.
void watch(QFileSystemWatcher &watcher, const QString &path);

// Watches exactly these paths from now on, the ones that exist: a replaced
// file drops out of a kernel watch, so callers re-arm after every change.
void watchOnly(QFileSystemWatcher &watcher, QStringList paths);

}
