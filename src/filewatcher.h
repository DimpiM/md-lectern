#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>

// Watches one file and reports when its content really changes or it goes away.
//
// Editors such as vim, VS Code and Zed save by writing a new file and renaming
// it over the old one. The kernel watch on the old file dies with it, so the
// watcher also watches the file's folder and re-arms the file after every event.
// It is purely event driven: nothing polls.
class FileWatcher : public QObject {
    Q_OBJECT

public:
    // Editors write a file in several steps (truncate, write, rename); events
    // closer together than this become one report.
    static constexpr int DebounceMilliseconds = 100;

    explicit FileWatcher(QObject *parent = nullptr);

    QString path() const;
    // Watches this file instead of the previous one, without reporting
    // anything for the switch itself. An empty path stops watching. Nothing
    // is read here: what counts as a change waits for setBaseline().
    void setPath(const QString &path);
    // The content the caller has shown, read by the caller on its own
    // thread: later reports are about differences from it. Comparing with
    // what was shown, rather than with a second read, means a save between
    // the caller's read and the watcher's is never missed. Changes seen
    // before the first baseline are checked once it is set.
    void setBaseline(bool exists, const QByteArray &contentHash);

    // What setBaseline() expects for these bytes.
    static QByteArray contentHash(QByteArrayView content);

signals:
    // The file's content differs from the last one seen, or it reappeared.
    void changed();
    void removed();

private:
    struct Snapshot {
        bool exists = false;
        QByteArray contentHash;
    };

    void scheduleCheck();
    void check();
    void report(const Snapshot &current);
    void rearm();
    void unwatchAll();
    // Only reads the file, so it may run on a worker thread.
    static Snapshot takeSnapshot(const QString &path);

    QString m_path;
    Snapshot m_last;
    bool m_hasBaseline = false;
    bool m_checkWhenBaselineArrives = false;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    bool m_checking = false;
    bool m_checkAgain = false;
};
