#include "backend.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <utility>

#include "documentloader.h"
#include "filepicker.h"

namespace {

const QStringList markdownSuffixes{"md", "markdown", "mdown", "mkd", "mkdn"};
const QStringList desktopSchemes{"http", "https", "mailto"};
const QString outlineOpenKey = QStringLiteral("view/outlineOpen");

} // namespace

Backend::Backend(FilePicker *picker, const Locations &locations, QObject *parent)
    : QObject(parent), m_picker(picker), m_urlOpener([](const QUrl &url) { QDesktopServices::openUrl(url); }),
      m_imageCache(locations.imageCache.isEmpty() ? RemoteImageLoader::defaultCacheDirectory() : locations.imageCache),
      m_settingsFile(locations.settingsFile), m_mermaid(locations.mermaidCache, locations.mmdc),
      m_images(m_imageCache) {
    if (!m_settingsFile.isEmpty())
        m_panels.setOutlineOpen(QSettings(m_settingsFile, QSettings::IniFormat).value(outlineOpenKey, false).toBool());
    connect(&m_panels, &ReaderPanels::outlineOpenChanged, this, &Backend::saveOutlineOpen);
    // One thread runs every load and recoloring in the order they were asked
    // for, and is the only one to use the highlighter.
    m_pool.setMaxThreadCount(1);
    if (m_picker) {
        connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { open(url.toString()); });
        connect(m_picker, &FilePicker::failed, this,
                [this](const QString &message) { setError(Error::PickerFailed, message); });
    }
    connect(&m_watcher, &FileWatcher::changed, this, &Backend::reload);
    connect(&m_watcher, &FileWatcher::removed, this, [this] { setError(Error::Removed); });
    connect(&m_mermaid, &MermaidRenderer::ready, this, [this](const QString &key, const QString &svgPath) {
        showDiagram(key, {QUrl::fromLocalFile(svgPath), {}});
    });
    connect(&m_mermaid, &MermaidRenderer::failed, this,
            [this](const QString &key, const DeferredMessage &message) { showDiagram(key, {{}, message}); });
    connect(&m_images, &RemoteImageLoader::ready, this, &Backend::showRemoteImage);
    connect(&m_images, &RemoteImageLoader::failed, this, &Backend::failRemoteImage);
}

QString Backend::defaultSettingsFile() {
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/md-lectern.conf");
}

void Backend::saveOutlineOpen() {
    emit outlineOpenChanged();
    if (m_settingsFile.isEmpty())
        return;
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.setValue(outlineOpenKey, m_panels.outlineOpen());
    settings.sync();
    if (settings.status() != QSettings::NoError)
        qWarning("md-lectern: could not save the settings to %s", qPrintable(m_settingsFile));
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
    case Error::Removed:
        return tr("%1 was deleted. This is the last version that was read.").arg(name);
    case Error::NotAFile:
        return tr("%1 is not a file that can be read.").arg(name);
    case Error::TooLarge:
        return tr("%1 is too large to read.").arg(name);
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

void Backend::setPalette(const QVariantMap &palette) {
    if (palette == m_palette)
        return;
    m_palette = palette;
    if (m_loading)
        m_recolorAfterLoad = true;
    else if (m_model.rowCount() > 0)
        recolorCode();
    requestDiagrams();
}

void Backend::retranslate() {
    emit errorTextChanged();
    m_model.retranslate();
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
    // The old file's error names the old file.
    setError(Error::None);
    m_filePath = absolute;
    m_watcher.setPath(m_filePath);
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
    QtConcurrent::run(&m_pool, [path = m_filePath, parser = m_parser, palette = m_palette,
                                imageCache = m_imageCache, highlighter = &m_highlighter] {
        return DocumentLoader::read(path, parser, palette, imageCache, *highlighter);
    }).then(this, [this, generation, keepPosition](const DocumentLoader::Result &result) {
        if (generation == m_generation)
            finishLoad(result, keepPosition);
    });
}

void Backend::finishLoad(const DocumentLoader::Result &result, bool keepPosition) {
    m_watcher.setBaseline(result.failure != DocumentLoader::Failure::NotFound, result.contentHash);
    if (result.failure != DocumentLoader::Failure::None)
        showLoadFailure(result, keepPosition);
    else
        showDocument(result, keepPosition);
    setLoading(false);
    if (std::exchange(m_recolorAfterLoad, false))
        recolorCode();
}

void Backend::showLoadFailure(const DocumentLoader::Result &result, bool keepPosition) {
    // A reload that fails keeps what the reader was looking at.
    if (!keepPosition) {
        m_model.setBlocks({});
        blocksChanged(true);
        requestDiagrams();
    }
    m_pendingAnchor.clear();
    setError(errorOf(result.failure), result.detail);
}

void Backend::showDocument(const DocumentLoader::Result &result, bool keepPosition) {
    setError(Error::None);
    m_model.setImages(withRemoteImageProgress(result.images));
    m_model.setHighlightedCode(result.highlighted);
    if (keepPosition)
        m_model.updateBlocks(result.blocks);
    else
        m_model.setBlocks(result.blocks);
    blocksChanged(!keepPosition);
    requestDiagrams();
    if (!m_pendingAnchor.isEmpty())
        jumpToAnchor(std::exchange(m_pendingAnchor, QString()));
}

// A web image being fetched, or one that failed, keeps saying so.
QHash<QString, ImageInfo> Backend::withRemoteImageProgress(QHash<QString, ImageInfo> images) const {
    for (auto it = images.begin(); it != images.end(); ++it) {
        const ImageInfo previous = m_model.images().value(it.key());
        if (it->shownUrl.isEmpty() && previous.location.url == it->location.url) {
            it->loading = previous.loading;
            it->error = previous.error;
        }
    }
    return images;
}

Backend::Error Backend::errorOf(DocumentLoader::Failure failure) {
    switch (failure) {
    case DocumentLoader::Failure::None:
        return Error::None;
    case DocumentLoader::Failure::NotFound:
        return Error::NotFound;
    case DocumentLoader::Failure::Unreadable:
        return Error::Unreadable;
    case DocumentLoader::Failure::NotAFile:
        return Error::NotAFile;
    case DocumentLoader::Failure::TooLarge:
        return Error::TooLarge;
    }
    return Error::Unreadable;
}

void Backend::blocksChanged(bool newDocument) {
    m_outline.setBlocks(m_model.blocks());
    // A link to a heading in the new document wins over the search's jump.
    if (newDocument && m_pendingAnchor.isEmpty())
        m_search.restart();
    else
        m_search.refresh();
}

void Backend::recolorCode() {
    QtConcurrent::run(&m_pool, [blocks = m_model.blocks(), palette = m_palette, highlighter = &m_highlighter] {
        return DocumentLoader::highlightCode(blocks, palette, *highlighter);
    }).then(this, [this](const QHash<CodeKey, QString> &highlighted) { m_model.setHighlightedCode(highlighted); });
}

// Every diagram is asked for as soon as the document is shown, in document
// order, so the first ones are ready first, and the ones in view come before
// those. Pictures for another palette or document are no longer wanted, and
// are not drawn. Until a new picture arrives, a diagram keeps the one it had,
// so a theme switch doesn't flash its source.
void Backend::requestDiagrams() {
    m_diagramSources.clear();
    QList<QString> keys;
    for (const Block &block : m_model.blocks()) {
        if (block.type != BlockType::Mermaid)
            continue;
        const QString key = m_mermaid.key(block.plainText, m_palette);
        if (m_diagramSources.contains(key))
            continue;
        m_diagramSources.insert(key, block.plainText);
        keys.append(key);
    }
    m_mermaid.keepOnly(QSet<QString>(keys.begin(), keys.end()));
    for (const QString &key : std::as_const(keys)) {
        if (const QString path = m_mermaid.request(m_diagramSources.value(key), m_palette); !path.isEmpty())
            showDiagram(key, {QUrl::fromLocalFile(path), {}});
    }
    emit diagramsRequested();
}

void Backend::showingDiagram(const QString &source) {
    m_mermaid.prioritize(m_mermaid.key(source, m_palette));
}

void Backend::stopDiagrams() {
    m_diagramSources.clear();
    m_mermaid.cancelAll();
}

void Backend::showDiagram(const QString &key, const DiagramInfo &diagram) {
    const auto source = m_diagramSources.constFind(key);
    if (source != m_diagramSources.constEnd())
        m_model.setDiagram(*source, diagram);
}

void Backend::requestRemoteImage(const QString &source) {
    ImageInfo image = m_model.images().value(source);
    if (image.location.kind != ImageLocation::Kind::Remote)
        return;
    image.loading = true;
    image.error = {};
    m_model.setImage(source, image);
    m_images.load(image.location.url);
}

// The picture's size is read off the GUI thread, like every other image's,
// before the view is told, so the row has its final height at once.
void Backend::showRemoteImage(const QUrl &url, const QUrl &localFile) {
    QtConcurrent::run([localFile] { return DocumentLoader::fileImageSize(localFile); })
        .then(this, [this, url, localFile](QSize size) {
            updateRemoteImages(url, [&](ImageInfo &image) {
                image.shownUrl = localFile;
                image.size = size;
                image.loading = false;
            });
        });
}

void Backend::failRemoteImage(const QUrl &url, const DeferredMessage &message) {
    updateRemoteImages(url, [&](ImageInfo &image) {
        image.loading = false;
        image.error = message;
    });
}

// The loader fetches an address once, whatever its #fragment, and reports
// it with the fragment of whichever image asked first; every image with
// that address is done.
void Backend::updateRemoteImages(const QUrl &url, const std::function<void(ImageInfo &)> &update) {
    const QUrl fetched = url.adjusted(QUrl::RemoveFragment);
    const QHash<QString, ImageInfo> images = m_model.images();
    for (auto it = images.cbegin(); it != images.cend(); ++it) {
        if (it->location.url.adjusted(QUrl::RemoveFragment) != fetched)
            continue;
        ImageInfo image = *it;
        update(image);
        m_model.setImage(it.key(), image);
    }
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
