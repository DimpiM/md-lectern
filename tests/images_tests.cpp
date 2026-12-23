#include <QFile>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "imageresolver.h"
#include "remoteimageloader.h"

namespace {

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A tiny HTTP server on localhost with canned answers, so the loader meets
// real sockets, headers and redirects without the internet.
class TestServer {
public:
    struct Answer {
        QByteArray statusAndHeaders;
        QByteArray body;
        // Leaves the request unanswered, like a server that hangs.
        bool silent = false;
    };

    TestServer() {
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this] { accept(); });
        m_server.listen(QHostAddress::LocalHost);
    }

    QUrl url(const QString &path) const {
        return QUrl(QString("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path));
    }

    void answer(const QByteArray &path, const Answer &answer) {
        m_answers.insert(path, answer);
    }

    int requests() const {
        return m_requests;
    }

private:
    void accept() {
        while (QTcpSocket *socket = m_server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { respond(socket); });
        }
    }

    void respond(QTcpSocket *socket) {
        QByteArray &request = m_pending[socket];
        request += socket->readAll();
        if (!request.contains("\r\n\r\n"))
            return;
        const QByteArray path = request.split(' ').value(1);
        m_pending.remove(socket);
        ++m_requests;
        const Answer answer = m_answers.value(path, {"404 Not Found\r\nContent-Type: text/plain", "missing"});
        if (answer.silent)
            return;
        socket->write("HTTP/1.1 " + answer.statusAndHeaders + "\r\nConnection: close\r\n\r\n" + answer.body);
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QByteArray, Answer> m_answers;
    QHash<QTcpSocket *, QByteArray> m_pending;
    int m_requests = 0;
};

QByteArray withLength(const QByteArray &statusAndHeaders, const QByteArray &body) {
    return statusAndHeaders + "\r\nContent-Length: " + QByteArray::number(body.size());
}

}

class ImagesTests : public QObject {
    Q_OBJECT

private:
    QByteArray m_png;

    // Waits for the one answer a load() gives.
    static bool settled(const QSignalSpy &ready, const QSignalSpy &failed) {
        return ready.count() + failed.count() == 1;
    }

private slots:
    void initTestCase() {
        // A proxy from the environment would carry localhost requests off.
        QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
        m_png = readFile(QFINDTESTDATA("data/img/gradient.png"));
        QVERIFY(!m_png.isEmpty());
    }

    void resolvesSources_data() {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("document");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("url");

        const int invalid = int(ImageLocation::Kind::Invalid);
        const int local = int(ImageLocation::Kind::Local);
        const int remote = int(ImageLocation::Kind::Remote);
        const int embedded = int(ImageLocation::Kind::Embedded);
        const QString doc = "/home/reader/notes/today.md";

        QTest::newRow("relative") << "img/a.png" << doc << local << "file:///home/reader/notes/img/a.png";
        QTest::newRow("dot") << "./a.png" << doc << local << "file:///home/reader/notes/a.png";
        QTest::newRow("parent") << "../shared/b.svg" << doc << local << "file:///home/reader/shared/b.svg";
        QTest::newRow("absolute") << "/usr/share/c.png" << doc << local << "file:///usr/share/c.png";
        QTest::newRow("spaces") << "my photo.png" << doc << local << "file:///home/reader/notes/my%20photo.png";
        QTest::newRow("percent-encoded") << "my%20photo.png" << doc << local
                                         << "file:///home/reader/notes/my%20photo.png";
        QTest::newRow("umlaut encoded") << "%C3%BCber.png" << doc << local << "file:///home/reader/notes/%C3%BCber.png";
        QTest::newRow("query and fragment") << "a.svg?v=2#part" << doc << local << "file:///home/reader/notes/a.svg";
        QTest::newRow("surrounding spaces") << "  a.png " << doc << local << "file:///home/reader/notes/a.png";
        QTest::newRow("file url") << "file:///tmp/d.png" << doc << local << "file:///tmp/d.png";
        QTest::newRow("file url localhost") << "file://localhost/tmp/d.png" << doc << local << "file:///tmp/d.png";
        QTest::newRow("file url other host") << "file://server/share/d.png" << doc << invalid << "";
        QTest::newRow("http") << "http://example.com/e.png" << doc << remote << "http://example.com/e.png";
        QTest::newRow("https upper case") << "HTTPS://example.com/e.png" << doc << remote << "https://example.com/e.png";
        QTest::newRow("http without host") << "http:///e.png" << doc << invalid << "";
        QTest::newRow("protocol relative") << "//example.com/e.png" << doc << invalid << "";
        QTest::newRow("data image") << "data:image/png;base64,iVBORw0KGgo=" << doc << embedded
                                    << "data:image/png;base64,iVBORw0KGgo=";
        QTest::newRow("data html") << "data:text/html,<script>alert(1)</script>" << doc << invalid << "";
        QTest::newRow("javascript") << "javascript:alert(1)" << doc << invalid << "";
        QTest::newRow("qrc") << "qrc:/Main.qml" << doc << invalid << "";
        QTest::newRow("ftp") << "ftp://example.com/f.png" << doc << invalid << "";
        QTest::newRow("empty") << "" << doc << invalid << "";
        QTest::newRow("relative without document") << "a.png" << "" << invalid << "";
        QTest::newRow("absolute without document") << "/tmp/a.png" << "" << local << "file:///tmp/a.png";
    }

    void resolvesSources() {
        QFETCH(QString, source);
        QFETCH(QString, document);
        QFETCH(int, kind);
        QFETCH(QString, url);

        const ImageLocation location = ImageResolver::resolve(source, document);
        QCOMPARE(int(location.kind), kind);
        QCOMPARE(location.url, QUrl(url));
    }

    void loadsAnImageIntoTheCache() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/a.png", {withLength("200 OK\r\nContent-Type: image/png", m_png), m_png});
        RemoteImageLoader loader(cache.path());
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        const QUrl url = server.url("/a.png");
        QVERIFY(!loader.isCached(url));
        loader.load(url);
        QVERIFY(loader.isLoading(url));
        QTRY_VERIFY(settled(ready, failed));

        QCOMPARE(failed.count(), 0);
        QCOMPARE(ready.first().at(0).toUrl(), url);
        const QString file = ready.first().at(1).toUrl().toLocalFile();
        QVERIFY(file.startsWith(cache.path() + "/"));
        QVERIFY(file.endsWith(".png"));
        QCOMPARE(readFile(file), m_png);
        QVERIFY(loader.isCached(url));
        QVERIFY(!loader.isLoading(url));
        QCOMPARE(loader.cachedFile(url).toLocalFile(), file);
        QCOMPARE(loader.revision(), 1);
    }

    void answersFromTheCacheWithoutTheNetwork() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/a.png", {withLength("200 OK\r\nContent-Type: image/png", m_png), m_png});
        const QUrl url = server.url("/a.png");
        {
            RemoteImageLoader first(cache.path());
            QSignalSpy ready(&first, &RemoteImageLoader::ready);
            first.load(url);
            QTRY_COMPARE(ready.count(), 1);
        }
        QCOMPARE(server.requests(), 1);

        // A fresh loader, as after a restart, finds it on disk and answers
        // before load() returns.
        RemoteImageLoader second(cache.path());
        QVERIFY(second.isCached(url));
        QVERIFY(second.isCached(QUrl(url.toString() + "#fragment")));
        QSignalSpy ready(&second, &RemoteImageLoader::ready);
        second.load(url);
        QCOMPARE(ready.count(), 1);
        QCOMPARE(readFile(ready.first().at(1).toUrl().toLocalFile()), m_png);
        QCOMPARE(server.requests(), 1);
    }

    void reportsAMissingImage() {
        QTemporaryDir cache;
        TestServer server;
        RemoteImageLoader loader(cache.path());
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(server.url("/nothing.png"));
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(ready.count(), 0);
        QVERIFY(!failed.first().at(1).value<DeferredMessage>()().isEmpty());
        QVERIFY(!loader.isCached(server.url("/nothing.png")));
        QVERIFY(QDir(cache.path()).isEmpty());
    }

    void refusesAnImageAnnouncedTooLarge() {
        QTemporaryDir cache;
        TestServer server;
        const QByteArray big(5000, 'x');
        server.answer("/big.png", {withLength("200 OK\r\nContent-Type: image/png", big), big});
        RemoteImageLoader loader(cache.path());
        loader.setMaximumBytes(1000);
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(server.url("/big.png"));
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(ready.count(), 0);
        QVERIFY(failed.first().at(1).value<DeferredMessage>()().contains("larger than"));
        QVERIFY(QDir(cache.path()).isEmpty());
    }

    void stopsAnImageThatGrowsTooLarge() {
        // No Content-Length: the size is only known by counting.
        QTemporaryDir cache;
        TestServer server;
        server.answer("/endless.png", {"200 OK\r\nContent-Type: image/png", QByteArray(50000, 'x')});
        RemoteImageLoader loader(cache.path());
        loader.setMaximumBytes(1000);
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(server.url("/endless.png"));
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(ready.count(), 0);
        QVERIFY(failed.first().at(1).value<DeferredMessage>()().contains("larger than"));
        QVERIFY(QDir(cache.path()).isEmpty());
    }

    void refusesWhatIsNoImage() {
        QTemporaryDir cache;
        TestServer server;
        const QByteArray page = "<html><body>hello</body></html>";
        server.answer("/page.png", {withLength("200 OK\r\nContent-Type: text/html; charset=utf-8", page), page});
        RemoteImageLoader loader(cache.path());
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(server.url("/page.png"));
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(ready.count(), 0);
        QVERIFY(failed.first().at(1).value<DeferredMessage>()().contains("not point to an image"));
        QVERIFY(QDir(cache.path()).isEmpty());
    }

    void refusesARedirectOffTheWeb() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/sneaky.png", {"302 Found\r\nLocation: file:///etc/passwd\r\nContent-Length: 0", {}});
        RemoteImageLoader loader(cache.path());
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(server.url("/sneaky.png"));
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(ready.count(), 0);
        QVERIFY(failed.first().at(1).value<DeferredMessage>()().contains("not on the web"));
        QVERIFY(QDir(cache.path()).isEmpty());
    }

    void followsARedirectOnTheWeb() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/moved.png", {"301 Moved Permanently\r\nLocation: /a.png\r\nContent-Length: 0", {}});
        server.answer("/a.png", {withLength("200 OK\r\nContent-Type: image/png", m_png), m_png});
        RemoteImageLoader loader(cache.path());
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        const QUrl url = server.url("/moved.png");
        loader.load(url);
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(failed.count(), 0);
        // Cached under the address the document wrote, not the one it moved to.
        QCOMPARE(ready.first().at(0).toUrl(), url);
        QVERIFY(loader.isCached(url));
        QCOMPARE(readFile(loader.cachedFile(url).toLocalFile()), m_png);
    }

    void givesUpOnASilentServer() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/slow.png", {{}, {}, true});
        RemoteImageLoader loader(cache.path());
        loader.setTimeout(std::chrono::milliseconds(200));
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(server.url("/slow.png"));
        QTRY_VERIFY(settled(ready, failed));
        QCOMPARE(ready.count(), 0);
        QVERIFY(failed.first().at(1).value<DeferredMessage>()().contains("too long"));
        QVERIFY(!loader.isLoading(server.url("/slow.png")));
    }

    void asksTheServerOnceWhileLoading() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/a.png", {withLength("200 OK\r\nContent-Type: image/png", m_png), m_png});
        RemoteImageLoader loader(cache.path());
        QSignalSpy ready(&loader, &RemoteImageLoader::ready);

        loader.load(server.url("/a.png"));
        loader.load(server.url("/a.png"));
        QTRY_COMPARE(ready.count(), 1);
        QTest::qWait(50);
        QCOMPARE(ready.count(), 1);
        QCOMPARE(server.requests(), 1);
    }

    void refusesAddressesOffTheWeb() {
        QTemporaryDir cache;
        RemoteImageLoader loader(cache.path());
        QSignalSpy failed(&loader, &RemoteImageLoader::failed);

        loader.load(QUrl("file:///etc/passwd"));
        loader.load(QUrl("ftp://example.com/a.png"));
        QCOMPARE(failed.count(), 2);
        QVERIFY(!loader.isCached(QUrl("file:///etc/passwd")));
    }

    void abandonsDownloadsWhenDestroyed() {
        QTemporaryDir cache;
        TestServer server;
        server.answer("/slow.png", {{}, {}, true});
        {
            RemoteImageLoader loader(cache.path());
            loader.load(server.url("/slow.png"));
            QTRY_COMPARE(server.requests(), 1);
        }
        QVERIFY(QDir(cache.path()).isEmpty());
    }

    void cachesUnderTheUsersCacheFolder() {
        QVERIFY(RemoteImageLoader::defaultCacheDirectory().endsWith("/md-lectern/images"));
        RemoteImageLoader loader;
        QCOMPARE(loader.cacheDirectory(), RemoteImageLoader::defaultCacheDirectory());
    }
};

QTEST_GUILESS_MAIN(ImagesTests)
#include "images_tests.moc"
