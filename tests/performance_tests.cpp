// Speed in the real window: a large document loads in the background in
// reasonable time, and the window keeps drawing while it does. The limits
// are generous on purpose (several times what a laptop needs), so the test
// catches a change that makes loading much slower or blocks the window, not
// a slow CI machine.
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include "backend.h"
#include "markdownparser.h"
#include "quickitems.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

namespace {

constexpr qint64 largeDocumentBytes = 5 * 1024 * 1024;
// About 0.13 s on a laptop, parsing and coloring every code block included.
constexpr qint64 largeDocumentLimitMs = 5000;
// 40 to 140 ms on a laptop, from loading Main.qml to the first frame.
constexpr qint64 firstFrameLimitMs = 2000;
// The longest the event loop may stand still while the document loads:
// handing a 5 MB model to the list takes a moment on the GUI thread, but
// parsing must not. About 35 ms on a laptop.
constexpr qint64 longestStallLimitMs = 1000;
// The diagrams and pictures arrive after the text; the window keeps
// drawing while they do.
constexpr int settleMs = 1000;
constexpr int tickIntervalMs = 10;
constexpr int frameTimeoutMs = 1000;

} // namespace

class PerformanceTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;

    // The showcase repeated up to the size, with its pictures beside it.
    QString writeLargeDocument() {
        const QString data = QFileInfo(QFINDTESTDATA("data/showcase.md")).absolutePath();
        QFile showcase(data + "/showcase.md");
        if (!showcase.open(QIODevice::ReadOnly) || !QDir(m_dir.path()).mkpath("img"))
            return {};
        const QByteArray once = showcase.readAll();
        for (const char *name : {"img/gradient.png", "img/diagram.svg"})
            if (!QFile::copy(data + "/" + name, m_dir.filePath(QString::fromUtf8(name))))
                return {};
        const QString path = m_dir.filePath("large.md");
        QFile large(path);
        if (!large.open(QIODevice::WriteOnly)
            || large.write(once.repeated(int(largeDocumentBytes / once.size()) + 1)) < largeDocumentBytes)
            return {};
        return path;
    }

private slots:
    void largeDocumentLoadsWithoutBlocking() {
        QVERIFY(m_dir.isValid());
        const QString path = writeLargeDocument();
        QVERIFY(!path.isEmpty());

        Translator translator(m_dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(m_dir.path());
        TextSize textSize(m_dir.filePath("shell.toml"), m_dir.filePath("theme-shell.toml"));
        Backend backend(nullptr, {m_dir.filePath("cache/mermaid"), QFINDTESTDATA("fake-mmdc"),
                                  m_dir.filePath("cache/images"), {}});
        backend.setParser(parseMarkdown);
        backend.setPalette(theme.colors());

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("textSize", &textSize);
        engine.rootContext()->setContextProperty("backend", &backend);

        QElapsedTimer clock;
        clock.start();
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QSignalSpy firstFrame(window, &QQuickWindow::frameSwapped);
        QVERIFY(firstFrame.wait(firstFrameLimitMs));
        const qint64 firstFrameMs = clock.elapsed();

        // A timer that should fire every few milliseconds shows how long
        // the event loop stood still at worst.
        QElapsedTimer sinceTick;
        qint64 longestStall = 0;
        QTimer ticker;
        ticker.setInterval(tickIntervalMs);
        connect(&ticker, &QTimer::timeout, this, [&] {
            longestStall = qMax(longestStall, sinceTick.restart());
        });

        clock.restart();
        sinceTick.start();
        ticker.start();
        backend.open(path);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.loading(), largeDocumentLimitMs);
        QSignalSpy frames(window, &QQuickWindow::frameSwapped);
        window->requestUpdate();
        QVERIFY(frames.wait(frameTimeoutMs));
        const qint64 loadMs = clock.elapsed();
        QTest::qWait(settleMs);
        ticker.stop();

        qInfo("first frame after %lld ms; %lld MB loaded and drawn in %lld ms (%d blocks), event loop stalled at most %lld ms",
              firstFrameMs, largeDocumentBytes / (1024 * 1024), loadMs, backend.model()->rowCount(), longestStall);
        QCOMPARE(backend.errorText(), QString());
        QVERIFY(backend.model()->rowCount() > 0);
        QVERIFY2(loadMs < largeDocumentLimitMs, qPrintable(QString::number(loadMs)));
        QVERIFY2(longestStall < longestStallLimitMs, qPrintable(QString::number(longestStall)));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(PerformanceTests)
#include "performance_tests.moc"
