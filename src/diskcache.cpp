#include "diskcache.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThreadPool>
#include <QTimeZone>
#include <algorithm>

namespace DiskCache {

QList<QString> entriesToRemove(QList<Entry> entries, const Limits &limits, const QDateTime &now) {
    std::sort(entries.begin(), entries.end(),
              [](const Entry &a, const Entry &b) { return a.lastUsed < b.lastUsed; });
    const QDateTime oldestKept = now.addSecs(-std::chrono::seconds(limits.maximumAge).count());
    qint64 totalBytes = 0;
    for (const Entry &entry : entries)
        totalBytes += entry.bytes;

    QList<QString> removed;
    for (const Entry &entry : entries) {
        if (entry.lastUsed >= oldestKept && totalBytes <= limits.maximumBytes)
            break;
        removed.append(entry.path);
        totalBytes -= entry.bytes;
    }
    return removed;
}

int prune(const QString &folder, const Limits &limits, const QDateTime &now) {
    QList<Entry> entries;
    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks);
    for (const QFileInfo &file : files)
        entries.append({file.filePath(), file.size(), file.lastModified(QTimeZone::UTC)});
    int removedCount = 0;
    for (const QString &path : entriesToRemove(entries, limits, now)) {
        if (QFile::remove(path))
            ++removedCount;
        else
            qWarning("DiskCache: cannot remove %s", qPrintable(path));
    }
    return removedCount;
}

void pruneInBackground(const QString &folder, const Limits &limits) {
    QThreadPool::globalInstance()->start([folder, limits] { prune(folder, limits); });
}

void markUsed(const QString &path) {
    QFile file(path);
    // Without write access the entry just ages; it is rendered or fetched
    // again once it is pruned.
    if (!file.open(QIODevice::ReadWrite) || !file.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileModificationTime))
        qWarning("DiskCache: cannot mark %s as used: %s", qPrintable(path), qPrintable(file.errorString()));
}

} // namespace DiskCache
