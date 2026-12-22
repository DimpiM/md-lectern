// Memory over time in the real window: resizing and scrolling a large
// document, and reloading it, must not make the reader keep growing. The
// reader this app replaces re-rendered on every resize and never gave the
// memory back, so this is the behavior that matters most.
#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <unistd.h>

#include "backend.h"
#include "markdownparser.h"
#include "quickitems.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

namespace {

// Large enough that the list holds only a small part of it at a time.
constexpr int showcaseCopies = 50;
// Rounds before the first measurement: caches (glyphs, delegates, the
// pictures, malloc's own arenas) fill up during these and are not a leak.
constexpr int warmUpRounds = 100;
constexpr int measuredRounds = 300;
constexpr int reloads = 50;
constexpr int warmUpReloads = 10;
// What RSS may still drift by after the warm-up. Without a leak it moves by
// 1 to 3 MB either way (malloc keeps freed pages in its arenas, the glyph
// cache settles), and stays flat over 1500 rounds; a leak of 64 KB per round
// adds about 20 MB over 300 rounds. So this catches any leak from about
// 35 KB per round up, without failing on the drift.
constexpr qint64 allowedGrowthBytes = 10 * 1024 * 1024;
// A picture wider than the column, so a new width can decode it again.
constexpr QSize photoSize(1600, 1200);
constexpr int narrowWidth = 480;
constexpr int widthSteps = 37;
constexpr int widthStep = 23;
constexpr int windowHeight = 800;
constexpr int frameTimeoutMs = 1000;

qint64 residentBytes() {
    QFile statm("/proc/self/statm");
    if (!statm.open(QIODevice::ReadOnly))
        return -1;
    const QList<QByteArray> fields = statm.readAll().split(' ');
    return fields.size() > 1 ? fields[1].toLongLong() * sysconf(_SC_PAGESIZE) : -1;
}

QString megabytes(qint64 bytes) {
    return QString::number(bytes / (1024.0 * 1024.0), 'f', 1) + " MB";
}

// Waits until the window has drawn a frame, so each step is laid out and
// rendered, not only queued.
bool waitForFrame(QQuickWindow *window) {
    QSignalSpy frames(window, &QQuickWindow::frameSwapped);
    window->requestUpdate();
    return frames.wait(frameTimeoutMs);
}

} // namespace

class MemoryTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_documentPath;
    std::unique_ptr<Translator> m_translator;
    std::unique_ptr<Theme> m_theme;
    std::unique_ptr<TextSize> m_textSize;
    std::unique_ptr<Backend> m_backend;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QStringList m_warnings;
    QQuickWindow *m_window = nullptr;
    QQuickItem *m_list = nullptr;

    // The showcase many times over, with its pictures beside it.
    bool writeLargeDocument() {
        const QString data = QFileInfo(QFINDTESTDATA("data/showcase.md")).absolutePath();
        QFile showcase(data + "/showcase.md");
        if (!showcase.open(QIODevice::ReadOnly) || !QDir(m_dir.path()).mkpath("img"))
            return false;
        const QByteArray once = showcase.readAll();
        if (!QFile::copy(data + "/img/diagram.svg", m_dir.filePath("img/diagram.svg")))
            return false;
        QImage photo(photoSize, QImage::Format_RGB32);
        photo.fill(Qt::darkCyan);
        if (!photo.save(m_dir.filePath("img/gradient.png")))
            return false;
        m_documentPath = m_dir.filePath("large.md");
        QFile large(m_documentPath);
        return large.open(QIODevice::WriteOnly) && large.write(once.repeated(showcaseCopies)) > 0;
    }

    // One round: a new width, and a page further down, wrapping to the top
    // at the end, so delegates are made, reused and re-wrapped.
    void resizeAndScroll(int round) {
        const int step = round % (2 * widthSteps);
        const int offset = (step < widthSteps ? step : 2 * widthSteps - step) * widthStep;
        m_window->resize(narrowWidth + offset, windowHeight);
        const qreal end = m_list->property("contentHeight").toReal() - m_list->height();
        qreal next = m_list->property("contentY").toReal() + m_list->height() * 0.9;
        if (next > end)
            next = m_list->property("originY").toReal();
        m_list->setProperty("contentY", next);
        QVERIFY(waitForFrame(m_window));
    }

    // A reload of an unchanged file draws nothing new, so a page of
    // scrolling afterwards makes the window lay out the reloaded rows.
    void reloadOnce(int round) {
        m_backend->reload();
        QTRY_VERIFY(!m_backend->loading());
        resizeAndScroll(round);
    }

private slots:
    void initTestCase() {
        QVERIFY(m_dir.isValid());
        QVERIFY(writeLargeDocument());

        m_translator = std::make_unique<Translator>(m_dir.filePath("language"));
        QCoreApplication::installTranslator(m_translator.get());
        m_theme = std::make_unique<Theme>(m_dir.path());
        m_textSize = std::make_unique<TextSize>(m_dir.filePath("shell.toml"), m_dir.filePath("theme-shell.toml"));
        m_backend = std::make_unique<Backend>(
            nullptr, Backend::Locations{m_dir.filePath("cache/mermaid"), QFINDTESTDATA("fake-mmdc"),
                                        m_dir.filePath("cache/images"), {}});
        m_backend->setParser(parseMarkdown);
        m_backend->setPalette(m_theme->colors());

        m_engine = std::make_unique<QQmlApplicationEngine>();
        connect(m_engine.get(), &QQmlEngine::warnings, this, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                m_warnings << error.toString();
        });
        m_engine->rootContext()->setContextProperty("translator", m_translator.get());
        m_engine->rootContext()->setContextProperty("theme", m_theme.get());
        m_engine->rootContext()->setContextProperty("textSize", m_textSize.get());
        m_engine->rootContext()->setContextProperty("backend", m_backend.get());
        m_engine->load(QUrl("qrc:/Main.qml"));
        QVERIFY(!m_engine->rootObjects().isEmpty());
        m_window = qobject_cast<QQuickWindow *>(m_engine->rootObjects().constFirst());
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));

        m_backend->open(m_documentPath);
        QTRY_VERIFY(!m_backend->loading());
        QCOMPARE(m_backend->errorText(), QString());
        m_list = QuickItems::named(m_window->contentItem(), "blocks");
        QVERIFY(m_list);
        QTRY_VERIFY(m_list->isVisible());
    }

    void cleanupTestCase() {
        QVERIFY2(m_warnings.isEmpty(), qPrintable(m_warnings.join('\n')));
        m_engine.reset();
        QCoreApplication::removeTranslator(m_translator.get());
    }

    void resizingAndScrollingDoesNotGrow() {
        for (int round = 0; round < warmUpRounds; ++round) {
            resizeAndScroll(round);
            if (QTest::currentTestFailed())
                return;
        }
        const qint64 before = residentBytes();
        QVERIFY(before > 0);
        for (int round = warmUpRounds; round < warmUpRounds + measuredRounds; ++round) {
            resizeAndScroll(round);
            if (QTest::currentTestFailed())
                return;
        }
        const qint64 after = residentBytes();
        qInfo("resize and scroll: %s after warm-up, %s after %d more rounds", qPrintable(megabytes(before)),
              qPrintable(megabytes(after)), measuredRounds);
        QVERIFY2(after - before < allowedGrowthBytes,
                 qPrintable(QString("grew from %1 to %2").arg(megabytes(before), megabytes(after))));
    }

    void reloadingDoesNotGrow() {
        for (int round = 0; round < warmUpReloads; ++round) {
            reloadOnce(round);
            if (QTest::currentTestFailed())
                return;
        }
        const qint64 before = residentBytes();
        for (int round = warmUpReloads; round < reloads; ++round) {
            reloadOnce(round);
            if (QTest::currentTestFailed())
                return;
        }
        const qint64 after = residentBytes();
        qInfo("reload: %s after warm-up, %s after %d more reloads", qPrintable(megabytes(before)),
              qPrintable(megabytes(after)), reloads - warmUpReloads);
        QVERIFY2(after - before < allowedGrowthBytes,
                 qPrintable(QString("grew from %1 to %2").arg(megabytes(before), megabytes(after))));
    }
};

QTEST_MAIN(MemoryTests)
#include "memory_tests.moc"
