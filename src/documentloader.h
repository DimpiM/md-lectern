#pragma once

#include <QHash>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <functional>

#include "block.h"
#include "blockmodel.h"

class CodeHighlighter;

// Everything that turns a file on disk into what the view shows: reading,
// parsing, measuring the images and coloring the code. It only reads, so it
// runs on the backend's worker thread and is tested without a window.
namespace DocumentLoader {

// Larger than any document anyone reads, and small enough that a wrong file
// (a disk image named .md) is refused rather than read into memory.
constexpr qint64 MaximumDocumentBytes = 64 * 1024 * 1024;

enum class Failure { None, NotFound, Unreadable, NotAFile, TooLarge };

struct Result {
    Failure failure = Failure::None;
    // Why a file couldn't be read, as the system says it.
    QString detail;
    // Of the bytes that were read, for the file watcher to compare with.
    QByteArray contentHash;
    BlockList blocks;
    QHash<QString, ImageInfo> images;
    QHash<CodeKey, QString> highlighted;
};

// Turns Markdown into blocks; must not touch anything but its argument.
using Parser = std::function<BlockList(const QString &markdown)>;

Result read(const QString &path, const Parser &parser, const QVariantMap &palette, const QString &imageCache,
            CodeHighlighter &highlighter);

// Where each image source points and how large it is, for a document at this
// path. Reads image headers and the web image cache.
QHash<QString, ImageInfo> describeImages(const BlockList &blocks, const QString &markdownFilePath,
                                         const QString &imageCache);

// Every code block's colored rich text, once per language and source.
QHash<CodeKey, QString> highlightCode(const BlockList &blocks, const QVariantMap &palette,
                                      CodeHighlighter &highlighter);

// The size of the picture in this file, from its header; invalid if it isn't
// a regular file holding an image.
QSize fileImageSize(const QUrl &file);

}
