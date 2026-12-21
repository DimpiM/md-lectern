#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QUrl>

#include <chrono>
#include <memory>

class QNetworkReply;

// Loads images from the web, but only when asked: a document must not make
// the reader contact a server just by being opened. Each image is saved once
// under the cache folder, named after the SHA-256 of its URL, so a second
// look (or the next start) shows it without the network.
class RemoteImageLoader : public QObject {
    Q_OBJECT
    // Grows whenever an image lands in the cache, so a QML binding that asks
    // isCached() or cachedFile() reads it too and asks again.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    static constexpr qint64 DefaultMaximumBytes = 20 * 1024 * 1024;
    static constexpr std::chrono::milliseconds DefaultTimeout{30000};

    // An empty folder means ~/.cache/md-quill/images; tests pass their own.
    explicit RemoteImageLoader(const QString &cacheDirectory = {}, QObject *parent = nullptr);
    ~RemoteImageLoader() override;

    // Starts loading an http or https image and answers with ready() or
    // failed(). An image already in the cache answers at once, before load()
    // returns; one already loading is not asked for twice.
    Q_INVOKABLE void load(const QUrl &url);

    Q_INVOKABLE bool isCached(const QUrl &url) const;
    // The cached copy as a "file:" URL, or an empty URL when there is none.
    Q_INVOKABLE QUrl cachedFile(const QUrl &url) const;
    Q_INVOKABLE bool isLoading(const QUrl &url) const;

    int revision() const;
    QString cacheDirectory() const;

    void setMaximumBytes(qint64 bytes);
    void setTimeout(std::chrono::milliseconds timeout);

    static QString defaultCacheDirectory();

signals:
    void ready(const QUrl &url, const QUrl &localFile);
    // The message is translated, ready to show to the reader.
    void failed(const QUrl &url, const QString &message);
    void revisionChanged();

private:
    struct Download;

    void startDownload(const QUrl &url);
    void receive(Download &download);
    void verifyRedirect(Download &download, const QUrl &target);
    void finish(const QUrl &key);
    QString complete(Download &download);
    void fail(Download &download, const QString &message);
    bool openCacheFile(Download &download);
    QString cacheBaseName(const QUrl &url) const;

    QString m_cacheDirectory;
    qint64 m_maximumBytes = DefaultMaximumBytes;
    std::chrono::milliseconds m_timeout = DefaultTimeout;
    int m_revision = 0;
    QNetworkAccessManager m_network;
    QHash<QUrl, std::shared_ptr<Download>> m_downloads;
};
