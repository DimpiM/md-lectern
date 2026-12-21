#pragma once

#include <QString>
#include <QUrl>

// Where an image block's source points, decided before anything is loaded.
// Only these three outcomes exist, so the view never hands an unchecked URL
// (a "qrc:", an "ftp:", a script) to an Image item.
struct ImageLocation {
    enum class Kind {
        // Nothing the reader is willing to show.
        Invalid,
        // A file on this machine; url is a "file:" URL.
        Local,
        // An image on the web; url is "http:" or "https:", loaded only on request.
        Remote,
        // An image written into the document as a "data:image/..." URL.
        Embedded,
    };

    Kind kind = Kind::Invalid;
    QUrl url;
};

namespace ImageResolver {

// Resolves an image source exactly as written in the Markdown against the
// document it came from. Relative paths are relative to the document's
// folder, like a browser resolves them against the page; they may be
// percent-encoded ("my%20photo.png") or not ("my photo.png").
ImageLocation resolve(const QString &source, const QString &markdownFilePath);

}
