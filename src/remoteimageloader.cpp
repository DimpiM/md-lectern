#include "remoteimageloader.h"

#include "diskcache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace {

constexpr int MaximumRedirects = 5;
constexpr qint64 BytesPerMegabyte = 1024 * 1024;
const QString FallbackExtension = QStringLiteral("image");
// An image comes back only through a click, so one is kept for longer than a
// diagram, which is redrawn on its own.
const DiskCache::Limits CACHE_LIMITS{200 * BytesPerMegabyte, std::chrono::hours(90 * 24)};

// The file name extension for each image type a server may send. A type not
// listed is still saved, under FallbackExtension, and Qt's image readers tell
// the format from the content.
const QHash<QString, QString> &extensionsByMimeType() {
    static const QHash<QString, QString> extensions{
        {"image/png", "png"},   {"image/jpeg", "jpg"},         {"image/gif", "gif"},
        {"image/webp", "webp"}, {"image/svg+xml", "svg"},      {"image/bmp", "bmp"},
        {"image/avif", "avif"}, {"image/tiff", "tiff"},        {"image/x-icon", "ico"},
        {"image/vnd.microsoft.icon", "ico"},
    };
    return extensions;
}

QStringList knownExtensions() {
    QStringList extensions = extensionsByMimeType().values();
    extensions.removeDuplicates();
    extensions.append(FallbackExtension);
    return extensions;
}

bool isWebUrl(const QUrl &url) {
    const QString scheme = url.scheme().toLower();
    return (scheme == "http" || scheme == "https") && !url.host().isEmpty();
}

// One cache entry per image, whatever fragment the document adds to the
// address; a server never sees the fragment anyway.
QUrl cacheKey(const QUrl &url) {
    return url.adjusted(QUrl::RemoveFragment);
}

QString mimeTypeOf(const QNetworkReply *reply) {
    return reply->header(QNetworkRequest::ContentTypeHeader).toString().section(';', 0, 0).trimmed().toLower();
}

int httpStatusOf(const QNetworkReply *reply) {
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

bool isSuccess(int httpStatus) {
    return httpStatus >= 200 && httpStatus < 300;
}

DeferredMessage redirectOffTheWebMessage() {
    return [] { return RemoteImageLoader::tr("The image redirected to an address that is not on the web."); };
}

DeferredMessage tooLargeMessage(qint64 maximumBytes) {
    return [maximumBytes] {
        return RemoteImageLoader::tr("The image is larger than %1 MB.").arg(maximumBytes / BytesPerMegabyte);
    };
}

DeferredMessage notAnImageMessage() {
    return [] { return RemoteImageLoader::tr("The address does not point to an image."); };
}

DeferredMessage notSavedMessage(const QSaveFile &file) {
    return [reason = file.errorString()] { return RemoteImageLoader::tr("The image could not be saved: %1").arg(reason); };
}

}

struct RemoteImageLoader::Download {
    QUrl requestedUrl;
    QNetworkReply *reply = nullptr;
    std::unique_ptr<QSaveFile> file;
    qint64 receivedBytes = 0;
    // Set by fail() before it aborts the reply, so finish() reports why
    // instead of Qt's "Operation canceled".
    DeferredMessage failureMessage;
    QTimer deadline;
    // Closing the window must not quit the app under a half-written image.
    QEventLoopLocker eventLoopLocker;
};

RemoteImageLoader::RemoteImageLoader(const QString &cacheDirectory, QObject *parent)
    : QObject(parent), m_cacheDirectory(cacheDirectory.isEmpty() ? defaultCacheDirectory() : cacheDirectory) {
    DiskCache::pruneInBackground(m_cacheDirectory, CACHE_LIMITS);
}

// Aborting a reply emits finished() at once; disconnected first, it can't
// reach a loader that is half destroyed. Each unfinished file is discarded.
RemoteImageLoader::~RemoteImageLoader() {
    for (const auto &download : std::as_const(m_downloads)) {
        download->reply->disconnect(this);
        download->reply->abort();
        delete download->reply;
    }
}

QString RemoteImageLoader::defaultCacheDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/md-lectern/images";
}

QString RemoteImageLoader::cacheDirectory() const {
    return m_cacheDirectory;
}

int RemoteImageLoader::revision() const {
    return m_revision;
}

void RemoteImageLoader::setMaximumBytes(qint64 bytes) {
    m_maximumBytes = bytes;
}

void RemoteImageLoader::setTimeout(std::chrono::milliseconds timeout) {
    m_timeout = timeout;
}

QString RemoteImageLoader::cacheBaseName(const QString &cacheDirectory, const QUrl &url) {
    const QByteArray hash = QCryptographicHash::hash(cacheKey(url).toEncoded(), QCryptographicHash::Sha256);
    return cacheDirectory + "/" + QString::fromLatin1(hash.toHex());
}

QUrl RemoteImageLoader::cachedFile(const QUrl &url) const {
    return cachedFileIn(m_cacheDirectory, url);
}

QUrl RemoteImageLoader::cachedFileIn(const QString &cacheDirectory, const QUrl &url) {
    if (!isWebUrl(url))
        return {};
    // Checking each known name rather than listing "<hash>.*" keeps
    // QSaveFile's temporary files, which share the prefix, out of it.
    const QString baseName = cacheBaseName(cacheDirectory, url);
    for (const QString &extension : knownExtensions()) {
        const QString path = baseName + "." + extension;
        if (QFileInfo(path).isFile())
            return QUrl::fromLocalFile(path);
    }
    return {};
}

bool RemoteImageLoader::isCached(const QUrl &url) const {
    return !cachedFile(url).isEmpty();
}

bool RemoteImageLoader::isLoading(const QUrl &url) const {
    return m_downloads.contains(cacheKey(url));
}

void RemoteImageLoader::load(const QUrl &url) {
    if (!isWebUrl(url)) {
        emit failed(url, [] { return tr("Only images from the web (http or https) can be loaded."); });
        return;
    }
    const QUrl cached = cachedFile(url);
    if (!cached.isEmpty()) {
        DiskCache::markUsed(cached.toLocalFile());
        emit ready(url, cached);
        return;
    }
    if (isLoading(url))
        return;
    if (!QDir().mkpath(m_cacheDirectory)) {
        emit failed(url, [folder = m_cacheDirectory] {
            return tr("The image cache folder %1 could not be created.").arg(folder);
        });
        return;
    }
    startDownload(url);
}

void RemoteImageLoader::startDownload(const QUrl &url) {
    QNetworkRequest request(cacheKey(url));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setMaximumRedirectsAllowed(MaximumRedirects);

    auto download = std::make_shared<Download>();
    download->requestedUrl = url;
    download->reply = m_network.get(request);
    m_downloads.insert(cacheKey(url), download);

    // The handlers hold the download weakly and keep it alive while they run,
    // because aborting inside one finishes the reply, which drops the entry.
    const std::weak_ptr<Download> weak = download;
    connect(download->reply, &QNetworkReply::readyRead, this, [this, weak] {
        if (const auto alive = weak.lock())
            receive(*alive);
    });
    connect(download->reply, &QNetworkReply::redirected, this, [this, weak](const QUrl &target) {
        if (const auto alive = weak.lock())
            verifyRedirect(*alive, target);
    });
    connect(download->reply, &QNetworkReply::finished, this, [this, key = cacheKey(url)] { finish(key); });

    download->deadline.setSingleShot(true);
    download->deadline.setInterval(m_timeout);
    connect(&download->deadline, &QTimer::timeout, this, [this, weak] {
        if (const auto alive = weak.lock())
            fail(*alive, [] { return tr("Loading the image took too long."); });
    });
    download->deadline.start();
}

void RemoteImageLoader::verifyRedirect(Download &download, const QUrl &target) {
    if (isWebUrl(download.reply->url().resolved(target)))
        emit download.reply->redirectAllowed();
    else
        fail(download, redirectOffTheWebMessage());
}

// Checks the answer before the first byte is kept: only an image, and none
// that announces itself as too large. A redirect's own answer never gets
// here; an error page's body is left for finish() to report.
bool RemoteImageLoader::openCacheFile(Download &download) {
    if (download.file)
        return true;
    const QString mimeType = mimeTypeOf(download.reply);
    if (!mimeType.startsWith("image/")) {
        fail(download, notAnImageMessage());
        return false;
    }
    if (download.reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > m_maximumBytes) {
        fail(download, tooLargeMessage(m_maximumBytes));
        return false;
    }
    const QString extension = extensionsByMimeType().value(mimeType, FallbackExtension);
    download.file = std::make_unique<QSaveFile>(cacheBaseName(m_cacheDirectory, download.requestedUrl) + "." + extension);
    download.file->setDirectWriteFallback(false);
    if (!download.file->open(QIODevice::WriteOnly)) {
        fail(download, notSavedMessage(*download.file));
        return false;
    }
    return true;
}

void RemoteImageLoader::receive(Download &download) {
    if (download.failureMessage)
        return;
    if (!isSuccess(httpStatusOf(download.reply))) {
        download.reply->readAll();
        return;
    }
    if (!openCacheFile(download))
        return;
    const QByteArray chunk = download.reply->readAll();
    download.receivedBytes += chunk.size();
    // Counted as it arrives, since a server may send no length or a false one.
    if (download.receivedBytes > m_maximumBytes) {
        fail(download, tooLargeMessage(m_maximumBytes));
        return;
    }
    if (download.file->write(chunk) != chunk.size())
        fail(download, notSavedMessage(*download.file));
}

void RemoteImageLoader::fail(Download &download, const DeferredMessage &message) {
    if (download.failureMessage)
        return;
    download.failureMessage = message;
    download.deadline.stop();
    if (!download.reply->isFinished())
        download.reply->abort();
}

void RemoteImageLoader::finish(const QUrl &key) {
    const std::shared_ptr<Download> download = m_downloads.take(key);
    if (!download)
        return;
    download->deadline.stop();
    download->reply->deleteLater();

    const DeferredMessage failure = complete(*download);
    if (failure) {
        emit failed(download->requestedUrl, failure);
        return;
    }
    ++m_revision;
    emit revisionChanged();
    emit ready(download->requestedUrl, QUrl::fromLocalFile(download->file->fileName()));
}

// Keeps the finished image in the cache, or says why not.
DeferredMessage RemoteImageLoader::complete(Download &download) {
    // Qt itself stops a redirect to a scheme it can't fetch, before
    // redirected() is raised, with a vague "unknown protocol". Only http and
    // https requests are ever made, so that error can only come from one.
    const QNetworkReply::NetworkError error = download.reply->error();
    if (!download.failureMessage
        && (error == QNetworkReply::ProtocolUnknownError || error == QNetworkReply::InsecureRedirectError))
        download.failureMessage = redirectOffTheWebMessage();
    if (!download.failureMessage && download.reply->error() != QNetworkReply::NoError)
        download.failureMessage = [reason = download.reply->errorString()] {
            return tr("The image could not be loaded: %1").arg(reason);
        };
    const int httpStatus = httpStatusOf(download.reply);
    if (!download.failureMessage && !isSuccess(httpStatus))
        download.failureMessage = [httpStatus] { return tr("The server answered with status %1.").arg(httpStatus); };
    // What arrived with the end of the reply, and an empty answer, which
    // never raised readyRead().
    receive(download);
    if (!download.failureMessage && download.receivedBytes == 0)
        download.failureMessage = notAnImageMessage();
    if (!download.failureMessage && !download.file->commit())
        download.failureMessage = notSavedMessage(*download.file);
    return download.failureMessage;
}
