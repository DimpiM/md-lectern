#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <chrono>

// Keeps a cache folder from growing without end. A file's modification time
// stands for its last use: a cache hit refreshes it, and the files unused for
// longest go first. Shared by the Mermaid diagrams and the web images.
namespace DiskCache {

struct Limits {
    qint64 maximumBytes = 0;
    std::chrono::hours maximumAge{0};
};

struct Entry {
    QString path;
    qint64 bytes = 0;
    QDateTime lastUsed;
};

// The entries to delete: every one older than the age limit, then the
// least recently used until the rest fits the size limit.
QList<QString> entriesToRemove(QList<Entry> entries, const Limits &limits, const QDateTime &now);

// Applies the limits to the files directly in folder and returns how many it
// deleted. Reads and deletes files, so it belongs on a worker thread.
int prune(const QString &folder, const Limits &limits, const QDateTime &now = QDateTime::currentDateTimeUtc());

// The same on a worker thread, so a start never waits for the disk.
void pruneInBackground(const QString &folder, const Limits &limits);

// Marks a cached file as just used.
void markUsed(const QString &path);

} // namespace DiskCache
