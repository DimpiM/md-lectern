#include "imageresolver.h"

#include <QDir>
#include <QFileInfo>

namespace {

const QString DataImagePrefix = QStringLiteral("data:image/");

ImageLocation invalid() {
    return {};
}

ImageLocation local(const QString &path) {
    return {ImageLocation::Kind::Local, QUrl::fromLocalFile(QDir::cleanPath(path))};
}

ImageLocation fromUrlWithScheme(const QString &source, const QUrl &url) {
    const QString scheme = url.scheme().toLower();
    if (scheme == "http" || scheme == "https")
        return url.host().isEmpty() ? invalid() : ImageLocation{ImageLocation::Kind::Remote, url};
    // A file URL naming another machine would make Qt try the network.
    if (scheme == "file") {
        const QString host = url.host();
        return host.isEmpty() || host == "localhost" ? local(url.path(QUrl::FullyDecoded)) : invalid();
    }
    // Only image data: a "data:text/html" or "data:application/..." has no
    // business in an Image item.
    if (scheme == "data")
        return source.startsWith(DataImagePrefix, Qt::CaseInsensitive)
                   ? ImageLocation{ImageLocation::Kind::Embedded, QUrl(source)}
                   : invalid();
    return invalid();
}

}

ImageLocation ImageResolver::resolve(const QString &rawSource, const QString &markdownFilePath) {
    const QString source = rawSource.trimmed();
    if (source.isEmpty())
        return invalid();

    const QUrl url(source, QUrl::TolerantMode);
    if (!url.isValid())
        return invalid();
    if (!url.scheme().isEmpty())
        return fromUrlWithScheme(source, url);
    // "//example.com/a.png" borrows the page's scheme in a browser; a file
    // has none to lend, so refuse rather than guess.
    if (!url.host().isEmpty())
        return invalid();

    // The path alone: a "?query" or "#fragment" means nothing to a file.
    const QString path = url.path(QUrl::FullyDecoded);
    if (path.isEmpty())
        return invalid();
    if (QDir::isAbsolutePath(path))
        return local(path);
    if (markdownFilePath.isEmpty())
        return invalid();
    return local(QFileInfo(markdownFilePath).absolutePath() + "/" + path);
}
