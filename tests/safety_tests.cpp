// What a document, a file name or another program can make the reader do:
// never show text as HTML, never touch the net without a click, never hang
// on a file that isn't a regular file.
#include <QBuffer>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QImage>
#include <QTcpSocket>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>
#include <sys/stat.h>

#include "backend.h"
#include "markdownparser.h"
#include "portalfilepicker.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

namespace {

// How long the window gets to load anything it wrongly would.
constexpr int SettleMilliseconds = 1500;
// A load that hangs never finishes; one that works is done well before this.
constexpr int LoadTimeoutMilliseconds = 3000;

bool makeFifo(const QString &path) {
    return mkfifo(QFile::encodeName(path).constData(), 0600) == 0;
}

bool writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QString readResource(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

// The Label and Text objects in a QML file that don't set textFormat in
// their own body, as "file:line". Nested objects are their own business.
QStringList textItemsWithoutFormat(const QString &fileName, const QString &qml) {
    static const QRegularExpression opener(QStringLiteral("^\\s*(?:[\\w.]+:\\s*)?(?:Label|Text)\\s*\\{"));
    static const QRegularExpression format(QStringLiteral("^\\s*textFormat\\s*:"));
    const QStringList lines = qml.split('\n');
    QStringList missing;
    for (qsizetype start = 0; start < lines.size(); ++start) {
        if (!opener.match(lines[start]).hasMatch())
            continue;
        int depth = 0;
        bool hasFormat = false;
        for (qsizetype line = start; line < lines.size(); ++line) {
            // A one-line object keeps its properties after the brace.
            const QString text = line == start ? lines[line].mid(lines[line].indexOf('{') + 1) : lines[line];
            if (depth == (line == start ? 0 : 1)) {
                for (const QString &statement : text.split(';'))
                    hasFormat = hasFormat || format.match(statement).hasMatch();
            }
            depth += int(lines[line].count('{') - lines[line].count('}'));
            if (depth <= 0)
                break;
        }
        if (!hasFormat)
            missing << QStringLiteral("%1:%2").arg(fileName).arg(start + 1);
    }
    return missing;
}

// The real window with the real backend and parser, its settings and caches
// in a temp folder.
struct Reader {
    QTemporaryDir dir;
    Translator translator{dir.filePath("language")};
    Theme theme{dir.path()};
    TextSize textSize{dir.filePath("shell.toml"), dir.filePath("theme-shell.toml")};
    std::unique_ptr<Backend> backend;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;

    Reader() {
        QCoreApplication::installTranslator(&translator);
        Backend::Locations locations{dir.filePath("mermaid"), dir.filePath("no-mmdc"), dir.filePath("images"),
                                     dir.filePath("settings.conf")};
        backend = std::make_unique<Backend>(nullptr, locations);
        backend->setParser(parseMarkdown);
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("textSize", &textSize);
        engine.rootContext()->setContextProperty("backend", backend.get());
    }

    ~Reader() { QCoreApplication::removeTranslator(&translator); }

    bool show() {
        engine.load(QUrl("qrc:/Main.qml"));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        return window && QTest::qWaitForWindowExposed(window);
    }

    bool open(const QString &path) {
        backend->open(path);
        return QTest::qWaitFor([this] { return !backend->loading(); });
    }
};

// A backend without a window, reading through the real parser, its caches
// in a temp folder.
struct Headless {
    QTemporaryDir dir;
    Backend backend{nullptr, {dir.filePath("mermaid"), dir.filePath("no-mmdc"), dir.filePath("images"), {}}};

    Headless() { backend.setParser(parseMarkdown); }

    bool open(const QString &path) {
        backend.open(path);
        return QTest::qWaitFor([this] { return !backend.loading(); }, LoadTimeoutMilliseconds);
    }

    ImageInfo image(const QString &source) { return backend.model()->images().value(source); }
};

QByteArray pngBytes() {
    QImage image(4, 3, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// Answers every request with a small PNG, and counts them.
class PictureServer : public QObject {
public:
    PictureServer() {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                ++requests;
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    if (!socket->readAll().contains("\r\n\r\n"))
                        return;
                    const QByteArray body = pngBytes();
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    QByteArray origin() const { return "http://127.0.0.1:" + QByteArray::number(m_server.serverPort()); }

    int requests = 0;

private:
    QTcpServer m_server;
};

} // namespace

class SafetyTests : public QObject {
    Q_OBJECT

private slots:
    // Qt reads text that looks like HTML as rich text unless told otherwise,
    // and then loads its <img> from the net at once. So every Label and Text
    // says how to read its text, and anything not built by the parser or the
    // highlighter is plain.
    void everyTextItemSaysHowToReadItsText() {
        QStringList missing;
        QStringList checked;
        QDirIterator qml(":/", {"*.qml"}, QDir::Files, QDirIterator::Subdirectories);
        while (qml.hasNext()) {
            const QString path = qml.next();
            checked << QFileInfo(path).fileName();
            missing << textItemsWithoutFormat(path, readResource(path));
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(", ")));

        // A QML file left out of the resources would escape the check, so
        // every one in the sources must have been read.
        const QStringList sources = QDir(QStringLiteral(MD_LECTERN_TEST_DATA "/../../src")).entryList({"*.qml"}, QDir::Files);
        QVERIFY(!sources.isEmpty());
        for (const QString &source : sources)
            QVERIFY2(checked.contains(source), qPrintable(source + " was not checked"));
    }

    void theFormatCheckFindsWhatItLooksFor() {
        QCOMPARE(textItemsWithoutFormat("a", "Label {\n    text: x\n}\n"), QStringList{"a:1"});
        QCOMPARE(textItemsWithoutFormat("a", "Label { text: x; textFormat: Text.PlainText }\n"), QStringList());
        QCOMPARE(textItemsWithoutFormat("a", "contentItem: Text {\n    Item {\n        textFormat: 1\n    }\n}\n"),
                 QStringList{"a:1"});
    }

    // A heading, an image's description and its title are the document's
    // words, even when they hold HTML: nothing may load from the net.
    void documentTextNeverReachesTheNet() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        int requests = 0;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            while (auto *socket = server.nextPendingConnection()) {
                ++requests;
                socket->deleteLater();
            }
        });
        const QByteArray origin = "http://127.0.0.1:" + QByteArray::number(server.serverPort());

        Reader reader;
        QVERIFY(reader.show());
        reader.backend->setOutlineOpen(true);
        const QString path = reader.dir.filePath("leak.md");
        QVERIFY(writeFile(path, "# Report <img src=\"" + origin + "/heading.png\">\n\n"
                                "![<img src=\"" + origin + "/alt.png\">](https://example.invalid/picture.png "
                                "\"<img src='" + origin + "/title.png'>\")\n"));
        QVERIFY(reader.open(path));
        QCOMPARE(reader.backend->model()->rowCount(), 2);
        QTest::qWait(SettleMilliseconds);
        QCOMPARE(requests, 0);
    }

    // A FIFO blocks whoever opens it until someone writes. The reader says
    // it isn't a file, and its one loading thread stays free.
    void fifoAsDocumentIsRefused() {
        Headless reader;
        const QString fifo = reader.dir.filePath("pipe.md");
        QVERIFY(makeFifo(fifo));
        QVERIFY(reader.open(fifo));
        QVERIFY2(reader.backend.errorText().contains("not a file"), qPrintable(reader.backend.errorText()));

        const QString text = reader.dir.filePath("text.md");
        QVERIFY(writeFile(text, "# Fine\n"));
        QVERIFY(reader.open(text));
        QCOMPARE(reader.backend.model()->rowCount(), 1);
    }

    void folderAndDeviceAsDocumentAreRefused() {
        Headless reader;
        const QString folder = reader.dir.filePath("folder.md");
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(reader.open(folder));
        QVERIFY2(reader.backend.errorText().contains("not a file"), qPrintable(reader.backend.errorText()));
        QVERIFY(reader.open("/dev/null"));
        QVERIFY2(reader.backend.errorText().contains("not a file"), qPrintable(reader.backend.errorText()));
    }

    // A huge file is refused before it is read; a sparse one costs no disk.
    void hugeDocumentIsRefused() {
        Headless reader;
        const QString huge = reader.dir.filePath("huge.md");
        QFile file(huge);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.resize(DocumentLoader::MaximumDocumentBytes + 1));
        file.close();
        QVERIFY(reader.open(huge));
        QVERIFY2(reader.backend.errorText().contains("too large"), qPrintable(reader.backend.errorText()));
    }

    // An image that is a FIFO or a device: the view's image loader would
    // wait on it for ever, so it is never handed one, and says why.
    void fifoAndDeviceAsImageAreNotShown() {
        Headless reader;
        QVERIFY(makeFifo(reader.dir.filePath("fifo")));
        const QString path = reader.dir.filePath("doc.md");
        QVERIFY(writeFile(path, "![f](fifo)\n\n![t](/dev/tty)\n\nAfter.\n"));
        QVERIFY(reader.open(path));
        QCOMPARE(reader.backend.errorText(), QString());
        for (const QString source : {"fifo", "/dev/tty"}) {
            const ImageInfo image = reader.image(source);
            QCOMPARE(image.shownUrl, QUrl());
            QVERIFY(image.error);
            QVERIFY2(image.error().contains("not a file"), qPrintable(image.error()));
        }
    }

    // The loader fetches an address once, whatever its #fragment; both
    // images wait for that one download and both show it.
    void sameWebImageWithAnotherFragmentLoadsToo() {
        PictureServer server;
        Headless reader;
        const QString first = server.origin() + "/a.png";
        const QString second = first + "#x";
        const QString path = reader.dir.filePath("doc.md");
        QVERIFY(writeFile(path, "![a](" + first.toUtf8() + ")\n\n![b](" + second.toUtf8() + ")\n"));
        QVERIFY(reader.open(path));
        reader.backend.requestRemoteImage(first);
        reader.backend.requestRemoteImage(second);
        QTRY_VERIFY_WITH_TIMEOUT(!reader.image(first).shownUrl.isEmpty(), LoadTimeoutMilliseconds);
        QTRY_VERIFY_WITH_TIMEOUT(!reader.image(second).shownUrl.isEmpty(), LoadTimeoutMilliseconds);
        QVERIFY(!reader.image(second).loading);
        QCOMPARE(reader.image(second).size, QSize(4, 3));
        QCOMPARE(server.requests, 1);
    }

    // A portal that hangs must not freeze the window: Ctrl+O sends its
    // request and returns at once. The "portal" is dbus-test-tool's black
    // hole, which takes every call and never answers, on a private bus.
    void hungPortalDoesNotFreezeTheWindow() {
        QProcess bus;
        bus.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        QVERIFY2(bus.waitForReadyRead(LoadTimeoutMilliseconds), "dbus-daemon is needed for this test");
        const QByteArray address = bus.readLine().trimmed();
        const QDBusConnection connection = QDBusConnection::connectToBus(QString::fromUtf8(address), "private");
        QVERIFY(connection.isConnected());

        const QString service = "org.mdlectern.HungPortal";
        QProcess blackHole;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert("DBUS_SESSION_BUS_ADDRESS", QString::fromUtf8(address));
        blackHole.setProcessEnvironment(environment);
        blackHole.start("dbus-test-tool", {"black-hole", "--name=" + service});
        QVERIFY2(blackHole.waitForStarted(), "dbus-test-tool is needed for this test");
        QVERIFY(QTest::qWaitFor([&] {
            return connection.interface()->isServiceRegistered(service).value();
        }, LoadTimeoutMilliseconds));

        PortalFilePicker picker(connection, service);
        QElapsedTimer timer;
        timer.start();
        picker.openDocument({});
        QVERIFY2(timer.elapsed() < SettleMilliseconds, qPrintable(QString::number(timer.elapsed())));

        QDBusConnection::disconnectFromBus("private");
        blackHole.kill();
        blackHole.waitForFinished();
        bus.kill();
        bus.waitForFinished();
    }
};

QTEST_MAIN(SafetyTests)
#include "safety_tests.moc"
