#include "filewatcher.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtConcurrent/QtConcurrentRun>
#include <utility>

#include "regularfile.h"

FileWatcher::FileWatcher(QObject *parent) : QObject(parent) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(DebounceMilliseconds);
    connect(&m_debounce, &QTimer::timeout, this, &FileWatcher::check);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &FileWatcher::scheduleCheck);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &FileWatcher::scheduleCheck);
}

QString FileWatcher::path() const {
    return m_path;
}

void FileWatcher::setPath(const QString &path) {
    const QString absolutePath = path.isEmpty() ? QString() : QFileInfo(path).absoluteFilePath();
    if (absolutePath == m_path)
        return;
    m_debounce.stop();
    unwatchAll();
    m_path = absolutePath;
    m_last = {};
    m_hasBaseline = false;
    m_checkWhenBaselineArrives = false;
    rearm();
}

void FileWatcher::setBaseline(bool exists, const QByteArray &contentHash) {
    m_last = {exists, contentHash};
    m_hasBaseline = true;
    if (std::exchange(m_checkWhenBaselineArrives, false))
        check();
}

QByteArray FileWatcher::contentHash(QByteArrayView content) {
    return QCryptographicHash::hash(content, QCryptographicHash::Sha256);
}

void FileWatcher::scheduleCheck() {
    // Restarting on every event lets a burst of writes settle into one check.
    m_debounce.start();
}

// Hashing a large file takes a while, so it runs on a worker thread. One
// check at a time keeps the snapshots in order; events during a check ask
// for one more afterwards.
void FileWatcher::check() {
    rearm();
    if (!m_hasBaseline) {
        m_checkWhenBaselineArrives = true;
        return;
    }
    if (m_checking) {
        m_checkAgain = true;
        return;
    }
    m_checking = true;
    QtConcurrent::run(&FileWatcher::takeSnapshot, m_path)
        .then(this, [this, path = m_path](const Snapshot &current) {
            m_checking = false;
            if (path == m_path)
                report(current);
            if (std::exchange(m_checkAgain, false))
                check();
        });
}

void FileWatcher::report(const Snapshot &current) {
    const Snapshot previous = std::exchange(m_last, current);
    if (previous.exists && !current.exists)
        emit removed();
    else if (current.exists && (!previous.exists || current.contentHash != previous.contentHash))
        emit changed();
}

void FileWatcher::rearm() {
    if (m_path.isEmpty())
        return;

    // Watching the nearest existing folder means a file whose folder is
    // deleted and made again is still found when it comes back.
    QDir folder = QFileInfo(m_path).dir();
    while (!folder.exists() && !folder.isRoot()) {
        if (!folder.cdUp())
            break;
    }
    const QString folderPath = folder.absolutePath();

    for (const QString &watched : m_watcher.directories()) {
        if (watched != folderPath)
            m_watcher.removePath(watched);
    }
    if (!m_watcher.directories().contains(folderPath) && !m_watcher.addPath(folderPath))
        qWarning("FileWatcher: cannot watch folder %s", qUtf8Printable(folderPath));

    // A rename or delete drops the kernel watch on the old file, so add the
    // file again whenever it exists but is no longer watched.
    if (QFileInfo::exists(m_path) && !m_watcher.files().contains(m_path)
        && !m_watcher.addPath(m_path))
        qWarning("FileWatcher: cannot watch file %s", qUtf8Printable(m_path));
}

void FileWatcher::unwatchAll() {
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
}

FileWatcher::Snapshot FileWatcher::takeSnapshot(const QString &path) {
    Snapshot snapshot;
    if (path.isEmpty())
        return snapshot;

    QFile file;
    switch (RegularFile::open(path, file)) {
    case RegularFile::Status::Missing:
        return snapshot;
    case RegularFile::Status::NotAFile:
    case RegularFile::Status::Failed:
        // Present but not readable as a document: a permission change is not
        // mistaken for a deletion, and a FIFO is never read.
        snapshot.exists = true;
        return snapshot;
    case RegularFile::Status::Opened:
        break;
    }
    snapshot.exists = true;

    // Comparing content rather than size and mtime ignores saves that leave
    // the text unchanged and catches same-size edits within one mtime tick.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        qWarning("FileWatcher: cannot read %s", qUtf8Printable(path));
    snapshot.contentHash = hash.result();
    return snapshot;
}
