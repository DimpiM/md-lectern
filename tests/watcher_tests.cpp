#include <cstdio>
#include <sys/stat.h>
#include <memory>

#include <QDir>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "filewatcher.h"
#include "watchedpaths.h"

namespace {

// Long enough for the debounce to fire and inotify to deliver on a busy machine.
constexpr int SettleMilliseconds = FileWatcher::DebounceMilliseconds * 5;
constexpr int SignalTimeoutMilliseconds = 3000;
constexpr int BurstWrites = 10;

bool writeDirectly(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(contents) == contents.size();
}

bool writeAtomically(const QString &path, const QByteArray &contents) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size()
        && file.commit();
}

// What vim and many other editors do: write a sibling, then rename it over.
bool replaceByRename(const QString &path, const QByteArray &contents) {
    const QString sibling = path + QStringLiteral(".swp-new");
    return writeDirectly(sibling, contents)
        && std::rename(QFile::encodeName(sibling).constData(), QFile::encodeName(path).constData())
        == 0;
}

// Watches the file as a reader does once it has shown it: the content it
// read is the baseline.
void watchAsShown(FileWatcher &watcher, const QString &path) {
    watcher.setPath(path);
    QFile file(path);
    const QByteArray content = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    watcher.setBaseline(file.exists(), FileWatcher::contentHash(content));
}

} // namespace

class WatcherTests : public QObject {
    Q_OBJECT

private slots:
    void init();
    void directWriteReportsChange();
    void atomicSaveReportsChange();
    void renameReplaceReportsChange();
    void renameReplaceKeepsWatchingAfterwards();
    void burstOfWritesReportsOnce();
    void unchangedContentReportsNothing();
    void deleteReportsRemovedAndRecreateReportsChanged();
    void otherFilesInFolderReportNothing();
    void setPathSwitchesFile();
    void emptyPathStopsWatching();
    void setPathReadsNothing();
    void changeBeforeTheBaselineIsCheckedAfterIt();
    void saveBetweenReadAndWatchIsReported();
    void fifoIsNeverRead();
    void nearestExistingFindsTheAncestor();
    void failedWatchIsReported();

private:
    QString filePath() const { return m_dir->filePath(QStringLiteral("doc.md")); }

    std::unique_ptr<QTemporaryDir> m_dir;
};

void WatcherTests::init() {
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    QVERIFY(writeDirectly(filePath(), "# One\n"));
}

void WatcherTests::directWriteReportsChange() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);

    QVERIFY(writeDirectly(filePath(), "# Two\n"));

    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 1);
}

void WatcherTests::atomicSaveReportsChange() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    QSignalSpy removed(&watcher, &FileWatcher::removed);

    QVERIFY(writeAtomically(filePath(), "# Two\n"));

    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(removed.count(), 0);
}

void WatcherTests::renameReplaceReportsChange() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    QSignalSpy removed(&watcher, &FileWatcher::removed);

    QVERIFY(replaceByRename(filePath(), "# Two\n"));

    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(removed.count(), 0);
}

void WatcherTests::renameReplaceKeepsWatchingAfterwards() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);

    QVERIFY(replaceByRename(filePath(), "# Two\n"));
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);

    // The file is a new inode now; a direct write to it must still be seen.
    QVERIFY(writeDirectly(filePath(), "# Three\n"));
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 2);
}

void WatcherTests::burstOfWritesReportsOnce() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);

    for (int round = 0; round < BurstWrites; ++round)
        QVERIFY(writeDirectly(filePath(), QByteArray("# Round ") + QByteArray::number(round)));

    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 1);
}

void WatcherTests::unchangedContentReportsNothing() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);

    QVERIFY(writeAtomically(filePath(), "# One\n"));

    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 0);
}

void WatcherTests::deleteReportsRemovedAndRecreateReportsChanged() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    QSignalSpy removed(&watcher, &FileWatcher::removed);

    QVERIFY(QFile::remove(filePath()));
    QVERIFY(removed.wait(SignalTimeoutMilliseconds));
    QCOMPARE(changed.count(), 0);

    // The same content as before still counts: the file came back.
    QVERIFY(writeDirectly(filePath(), "# One\n"));
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(removed.count(), 1);
}

void WatcherTests::otherFilesInFolderReportNothing() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    QSignalSpy removed(&watcher, &FileWatcher::removed);

    const QString other = m_dir->filePath(QStringLiteral("other.md"));
    QVERIFY(writeDirectly(other, "other"));
    QVERIFY(writeAtomically(other, "other again"));
    QVERIFY(QFile::remove(other));

    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(removed.count(), 0);
}

void WatcherTests::setPathSwitchesFile() {
    const QString second = m_dir->filePath(QStringLiteral("second.md"));
    QVERIFY(writeDirectly(second, "# Second\n"));

    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    watchAsShown(watcher, second);
    QCOMPARE(watcher.path(), QFileInfo(second).absoluteFilePath());

    QVERIFY(writeDirectly(filePath(), "# Old file edited\n"));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 0);

    QVERIFY(writeDirectly(second, "# Second edited\n"));
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 1);
}

void WatcherTests::emptyPathStopsWatching() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    QSignalSpy removed(&watcher, &FileWatcher::removed);
    watcher.setPath(QString());

    QVERIFY(writeDirectly(filePath(), "# Two\n"));
    QVERIFY(QFile::remove(filePath()));

    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(removed.count(), 0);
}

// Opening a file must not read it on the GUI thread: a FIFO would block
// for ever there. setPath only arms the kernel watches.
void WatcherTests::setPathReadsNothing() {
    const QString fifo = m_dir->filePath(QStringLiteral("pipe.md"));
    QVERIFY(mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
    QElapsedTimer timer;
    timer.start();
    FileWatcher watcher;
    watcher.setPath(fifo);
    QVERIFY(timer.elapsed() < SettleMilliseconds);
}

// Until the reader says what it showed, there is nothing to compare with;
// the change is checked as soon as there is.
void WatcherTests::changeBeforeTheBaselineIsCheckedAfterIt() {
    FileWatcher watcher;
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    watcher.setPath(filePath());
    QVERIFY(writeDirectly(filePath(), "# Two\n"));
    QTest::qWait(SettleMilliseconds);
    QCOMPARE(changed.count(), 0);

    watcher.setBaseline(true, FileWatcher::contentHash("# One\n"));
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
}

// The reader read "# One", then the file was saved before the watcher ever
// looked: the reader is out of date, and must hear about it.
void WatcherTests::saveBetweenReadAndWatchIsReported() {
    FileWatcher watcher;
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    watcher.setPath(filePath());
    watcher.setBaseline(true, FileWatcher::contentHash("# One\n"));
    QVERIFY(writeAtomically(filePath(), "# Saved in between\n"));
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
}

// A FIFO put in the file's place is never opened for reading, which would
// block the checking thread, and with it quitting.
void WatcherTests::fifoIsNeverRead() {
    FileWatcher watcher;
    watchAsShown(watcher, filePath());
    QSignalSpy changed(&watcher, &FileWatcher::changed);
    QSignalSpy removed(&watcher, &FileWatcher::removed);
    QVERIFY(QFile::remove(filePath()));
    QVERIFY(mkfifo(QFile::encodeName(filePath()).constData(), 0600) == 0);
    QVERIFY(changed.wait(SignalTimeoutMilliseconds));
    QCOMPARE(removed.count(), 0);
}

void WatcherTests::nearestExistingFindsTheAncestor() {
    const QString missing = m_dir->filePath(QStringLiteral("not/yet/there.toml"));
    QCOMPARE(WatchedPaths::nearestExisting(missing), QFileInfo(m_dir->path()).absoluteFilePath());
    QCOMPARE(WatchedPaths::nearestExisting(filePath()), QFileInfo(filePath()).absoluteFilePath());
}

// A watch that can't be set up means changes are missed: that is said, not
// swallowed.
void WatcherTests::failedWatchIsReported() {
    QFileSystemWatcher watcher;
    const QString missing = m_dir->filePath(QStringLiteral("missing.md"));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression("cannot watch .*missing\\.md"));
    WatchedPaths::watch(watcher, missing);
    WatchedPaths::watchOnly(watcher, {missing, m_dir->path()});
    QCOMPARE(watcher.directories(), QStringList{m_dir->path()});
}

QTEST_GUILESS_MAIN(WatcherTests)
#include "watcher_tests.moc"
