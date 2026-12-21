#include "backend.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <utility>

#include "filepicker.h"

namespace {

const QStringList markdownSuffixes{"md", "markdown", "mdown", "mkd", "mkdn"};
const QStringList desktopSchemes{"http", "https", "mailto"};

// Only the image headers are read, so this stays cheap for large images.
QHash<QString, QSize> readImageSizes(const BlockList &blocks, const QString &directory) {
    QHash<QString, QSize> sizes;
    for (const Block &block : blocks) {
        if (block.type != BlockType::Image || sizes.contains(block.imageSource))
            continue;
        const QUrl url = BlockModel::resolveImage(block.imageSource, directory);
        if (!url.isLocalFile())
            continue;
        QImageReader reader(url.toLocalFile());
        reader.setAutoTransform(true);
        if (const QSize size = reader.size(); size.isValid())
            sizes.insert(block.imageSource, reader.transformation() & QImageIOHandler::TransformationRotate90
                                                ? size.transposed() : size);
    }
    return sizes;
}

} // namespace

Backend::Backend(FilePicker *picker, QObject *parent)
    : QObject(parent), m_picker(picker), m_urlOpener([](const QUrl &url) { QDesktopServices::openUrl(url); }) {
    if (m_picker) {
        connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { open(url.toString()); });
        connect(m_picker, &FilePicker::failed, this,
                [this](const QString &message) { setError(Error::PickerFailed, message); });
    }
}

QString Backend::title() const {
    return QFileInfo(m_filePath).fileName();
}

QString Backend::errorText() const {
    const QString name = QFileInfo(m_filePath).fileName();
    switch (m_error) {
    case Error::None:
        return {};
    case Error::NotFound:
        return tr("%1 does not exist.").arg(name);
    case Error::Unreadable:
        return tr("%1 could not be read: %2").arg(name, m_errorDetail);
    case Error::NoPicker:
        return tr("There is no file chooser to open files with.");
    case Error::PickerFailed:
        return m_errorDetail;
    }
    return {};
}

void Backend::setZoom(qreal zoom) {
    // Rounded to the step, so zooming in and out again lands exactly on 100 %.
    const qreal steps = std::round(std::clamp(zoom, minimumZoom, maximumZoom) / zoomStep);
    const qreal rounded = steps * zoomStep;
    if (qFuzzyCompare(rounded, m_zoom))
        return;
    m_zoom = rounded;
    emit zoomChanged();
}

void Backend::setParser(Parser parser) {
    m_parser = std::move(parser);
}

void Backend::setUrlOpener(UrlOpener opener) {
    m_urlOpener = std::move(opener);
}

void Backend::open(const QString &pathOrUrl) {
    const QUrl url(pathOrUrl);
    const QString path = url.isLocalFile() ? url.toLocalFile() : pathOrUrl;
    if (path.isEmpty())
        return;
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (absolute == m_filePath) {
        reload();
        return;
    }
    m_filePath = absolute;
    m_model.setDocumentDirectory(documentDirectory());
    emit filePathChanged();
    load(false);
}

void Backend::reload() {
    if (!m_filePath.isEmpty())
        load(true);
}

void Backend::pickFile() {
    if (!m_picker) {
        setError(Error::NoPicker);
        return;
    }
    m_picker->openDocument(m_filePath.isEmpty() ? QString() : documentDirectory());
}

void Backend::load(bool keepPosition) {
    const int generation = ++m_generation;
    setLoading(true);
    QtConcurrent::run([path = m_filePath, directory = documentDirectory(), parser = m_parser] {
        LoadResult result;
        QFile file(path);
        if (!file.exists()) {
            result.error = Error::NotFound;
        } else if (!file.open(QIODevice::ReadOnly)) {
            result.error = Error::Unreadable;
            result.detail = file.errorString();
        } else {
            result.blocks = parser(QString::fromUtf8(file.readAll()));
            result.imageSizes = readImageSizes(result.blocks, directory);
        }
        return result;
    }).then(this, [this, generation, keepPosition](const LoadResult &result) {
        if (generation == m_generation)
            finishLoad(result, keepPosition);
    });
}

void Backend::finishLoad(const LoadResult &result, bool keepPosition) {
    if (result.error != Error::None) {
        m_model.setBlocks({});
        m_pendingAnchor.clear();
        setError(result.error, result.detail);
    } else {
        setError(Error::None);
        m_model.setImageSizes(result.imageSizes);
        if (keepPosition)
            m_model.updateBlocks(result.blocks);
        else
            m_model.setBlocks(result.blocks);
        if (!m_pendingAnchor.isEmpty())
            jumpToAnchor(std::exchange(m_pendingAnchor, QString()));
    }
    setLoading(false);
}

void Backend::openLink(const QString &href) {
    if (href.startsWith('#')) {
        jumpToAnchor(QUrl::fromPercentEncoding(href.mid(1).toUtf8()));
        return;
    }
    const QUrl url(href);
    if (desktopSchemes.contains(url.scheme().toLower())) {
        m_urlOpener(url);
        return;
    }
    // Anything else that isn't a local Markdown file is not ours to open.
    if (!url.scheme().isEmpty() && !url.isLocalFile())
        return;
    const QString path = QUrl::fromLocalFile(documentDirectory() + '/').resolved(url).toLocalFile();
    if (!isMarkdownFile(path))
        return;
    const QString anchor = url.fragment(QUrl::FullyDecoded);
    if (QFileInfo(path).absoluteFilePath() == m_filePath) {
        jumpToAnchor(anchor);
        return;
    }
    m_pendingAnchor = anchor;
    open(path);
}

void Backend::requestRemoteImage(const QString &url) {
    emit remoteImageRequested(url);
}

void Backend::jumpToAnchor(const QString &anchor) {
    if (const int row = m_model.rowOfAnchor(anchor); row >= 0)
        emit anchorRequested(row);
}

void Backend::setError(Error error, const QString &detail) {
    if (error == m_error && detail == m_errorDetail)
        return;
    m_error = error;
    m_errorDetail = detail;
    emit errorTextChanged();
}

void Backend::setLoading(bool loading) {
    if (loading == m_loading)
        return;
    m_loading = loading;
    emit loadingChanged();
}

QString Backend::documentDirectory() const {
    return QFileInfo(m_filePath).absolutePath();
}

bool Backend::isMarkdownFile(const QString &path) {
    return markdownSuffixes.contains(QFileInfo(path).suffix().toLower());
}

BlockList Backend::plainTextParser(const QString &markdown) {
    if (markdown.trimmed().isEmpty())
        return {};
    Block block;
    block.plainText = markdown;
    block.richText = markdown.toHtmlEscaped().replace('\n', "<br>");
    return {block};
}
