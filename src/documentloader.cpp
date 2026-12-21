#include "documentloader.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QObject>

#include "codehighlighter.h"
#include "diskcache.h"
#include "filewatcher.h"
#include "regularfile.h"
#include "remoteimageloader.h"

namespace {

// The bytes of a "data:image/...;base64,..." URL.
QByteArray embeddedBytes(const QUrl &url) {
    const QString path = url.path(QUrl::FullyEncoded);
    const qsizetype comma = path.indexOf(',');
    if (comma < 0)
        return {};
    const QByteArray payload = QByteArray::fromPercentEncoding(path.mid(comma + 1).toLatin1());
    const bool base64 = path.left(comma).endsWith(";base64", Qt::CaseInsensitive);
    return base64 ? QByteArray::fromBase64(payload) : payload;
}

// Only the image header is read, so this stays cheap for large images.
QSize imageSize(QImageReader &reader) {
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (!size.isValid())
        return {};
    return reader.transformation() & QImageIOHandler::TransformationRotate90 ? size.transposed() : size;
}

QSize embeddedImageSize(const QUrl &url) {
    QByteArray bytes = embeddedBytes(url);
    QBuffer buffer(&bytes);
    QImageReader reader(&buffer);
    return imageSize(reader);
}

// A local image's picture and size. A FIFO or a device is never handed to
// the view, whose image loader would wait on it for ever.
void describeLocalImage(ImageInfo &image) {
    const QString path = image.location.url.toLocalFile();
    QFile file;
    switch (RegularFile::open(path, file)) {
    case RegularFile::Status::Opened: {
        QImageReader reader(&file);
        image.size = imageSize(reader);
        image.shownUrl = image.location.url;
        break;
    }
    case RegularFile::Status::NotAFile:
        image.error = [name = QFileInfo(path).fileName()] {
            return QObject::tr("%1 is not a file, so it is not shown.").arg(name);
        };
        break;
    case RegularFile::Status::Missing:
    case RegularFile::Status::Failed:
        // Without a size the view doesn't load it, and says it could not be.
        image.shownUrl = image.location.url;
        break;
    }
}

DocumentLoader::Result failure(DocumentLoader::Failure kind, const QString &detail = {}) {
    DocumentLoader::Result result;
    result.failure = kind;
    result.detail = detail;
    return result;
}

} // namespace

DocumentLoader::Result DocumentLoader::read(const QString &path, const Parser &parser, const QVariantMap &palette,
                                            const QString &imageCache, CodeHighlighter &highlighter) {
    QFile file;
    QString error;
    switch (RegularFile::open(path, file, &error)) {
    case RegularFile::Status::Missing:
        return failure(Failure::NotFound);
    case RegularFile::Status::NotAFile:
        return failure(Failure::NotAFile);
    case RegularFile::Status::Failed:
        return failure(Failure::Unreadable, error);
    case RegularFile::Status::Opened:
        break;
    }
    if (file.size() > MaximumDocumentBytes)
        return failure(Failure::TooLarge);
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return failure(Failure::Unreadable, file.errorString());

    Result result;
    result.contentHash = FileWatcher::contentHash(bytes);
    result.blocks = parser(QString::fromUtf8(bytes));
    result.images = describeImages(result.blocks, path, imageCache);
    result.highlighted = highlightCode(result.blocks, palette, highlighter);
    return result;
}

QHash<QString, ImageInfo> DocumentLoader::describeImages(const BlockList &blocks, const QString &markdownFilePath,
                                                         const QString &imageCache) {
    QHash<QString, ImageInfo> images;
    for (const Block &block : blocks) {
        if (block.type != BlockType::Image || images.contains(block.imageSource))
            continue;
        ImageInfo image;
        image.location = ImageResolver::resolve(block.imageSource, markdownFilePath);
        switch (image.location.kind) {
        case ImageLocation::Kind::Local:
            describeLocalImage(image);
            break;
        case ImageLocation::Kind::Embedded:
            image.shownUrl = image.location.url;
            image.size = embeddedImageSize(image.shownUrl);
            break;
        case ImageLocation::Kind::Remote:
            // Fetched before, so it shows without asking the net again.
            image.shownUrl = RemoteImageLoader::cachedFileIn(imageCache, image.location.url);
            if (!image.shownUrl.isEmpty()) {
                DiskCache::markUsed(image.shownUrl.toLocalFile());
                image.size = fileImageSize(image.shownUrl);
            }
            break;
        case ImageLocation::Kind::Invalid:
            break;
        }
        images.insert(block.imageSource, image);
    }
    return images;
}

QHash<CodeKey, QString> DocumentLoader::highlightCode(const BlockList &blocks, const QVariantMap &palette,
                                                      CodeHighlighter &highlighter) {
    highlighter.setPalette(palette);
    QHash<CodeKey, QString> highlighted;
    for (const Block &block : blocks) {
        const CodeKey key = BlockModel::codeKey(block);
        if (block.type == BlockType::Code && !highlighted.contains(key))
            highlighted.insert(key, highlighter.highlight(block.plainText, block.codeLanguage));
    }
    return highlighted;
}

QSize DocumentLoader::fileImageSize(const QUrl &file) {
    QFile opened;
    if (RegularFile::open(file.toLocalFile(), opened) != RegularFile::Status::Opened)
        return {};
    QImageReader reader(&opened);
    return imageSize(reader);
}
