#pragma once

#include <QObject>
#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>
#include <functional>

#include "block.h"
#include "blockmodel.h"
#include "codehighlighter.h"
#include "documentloader.h"
#include "documentsearch.h"
#include "filewatcher.h"
#include "mermaidrenderer.h"
#include "outlinemodel.h"
#include "readerpanels.h"
#include "remoteimageloader.h"

class FilePicker;

// The open document for the window: which file, its blocks, whether it is
// loading, and what went wrong. Reading, parsing, coloring code and looking at
// images run on a worker thread, so a large file never freezes the window.
// It also watches the file, renders the Mermaid diagrams and loads web images
// once the reader asks for them, and hands all of it to the model.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString filePath READ filePath NOTIFY filePathChanged)
    Q_PROPERTY(QString title READ title NOTIFY filePathChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(BlockModel *model READ model CONSTANT)
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(OutlineModel *outline READ outline CONSTANT)
    Q_PROPERTY(DocumentSearch *search READ search CONSTANT)
    // Whether the table of contents is shown; remembered between runs.
    Q_PROPERTY(bool outlineOpen READ outlineOpen WRITE setOutlineOpen NOTIFY outlineOpenChanged)
    Q_PROPERTY(ReaderPanels *panels READ panels CONSTANT)

public:
    // Turns Markdown into blocks. Runs on a worker thread, so it must not
    // touch anything but its argument.
    using Parser = DocumentLoader::Parser;
    // Hands a link to the desktop. Tests replace it to see what would open.
    using UrlOpener = std::function<void(const QUrl &url)>;

    // Where rendered diagrams and fetched images are kept, and which mmdc
    // draws the diagrams. Empty means the user's cache and the mmdc on PATH;
    // tests point them at temp folders and a fake. Without a settings file,
    // nothing the reader changes is remembered: main() passes the user's.
    struct Locations {
        QString mermaidCache;
        QString mmdc;
        QString imageCache;
        QString settingsFile;
    };

    // Where the app keeps what it remembers between runs.
    static QString defaultSettingsFile();

    static constexpr qreal minimumZoom = 0.5;
    static constexpr qreal maximumZoom = 3.0;
    static constexpr qreal zoomStep = 0.1;

    // The picker may be null: then Ctrl+O reports that it can't open files.
    explicit Backend(FilePicker *picker = nullptr, const Locations &locations = {}, QObject *parent = nullptr);

    QString filePath() const { return m_filePath; }
    QString title() const;
    QString errorText() const;
    bool loading() const { return m_loading; }
    BlockModel *model() { return &m_model; }
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal zoom);
    OutlineModel *outline() { return &m_outline; }
    DocumentSearch *search() { return &m_search; }
    bool outlineOpen() const { return m_panels.outlineOpen(); }
    void setOutlineOpen(bool open) { m_panels.setOutlineOpen(open); }
    ReaderPanels *panels() { return &m_panels; }

    void setParser(Parser parser);
    void setUrlOpener(UrlOpener opener);

    // A path or a file:// URL. Opening the file that is already open reloads it.
    Q_INVOKABLE void open(const QString &pathOrUrl);
    // Reads the file again and keeps the view where it is.
    Q_INVOKABLE void reload();
    Q_INVOKABLE void pickFile();
    // A link the reader clicked: web and mail links go to the desktop, other
    // Markdown files open here, and #anchors jump to their heading.
    Q_INVOKABLE void openLink(const QString &href);
    // The reader asked to see a web image; nothing loads one before that.
    Q_INVOKABLE void requestRemoteImage(const QString &source);
    // A diagram block in or near the view: its picture is drawn before the
    // ones further away.
    Q_INVOKABLE void showingDiagram(const QString &source);
    Q_INVOKABLE void zoomIn() { setZoom(m_zoom + zoomStep); }
    Q_INVOKABLE void zoomOut() { setZoom(m_zoom - zoomStep); }
    Q_INVOKABLE void resetZoom() { setZoom(1.0); }

    // The fallback until a real parser is set: the whole text as one paragraph.
    static BlockList plainTextParser(const QString &markdown);
    static bool isMarkdownFile(const QString &path);

public slots:
    // The theme's colors, as Theme::colors gives them, for code and diagrams.
    void setPalette(const QVariantMap &palette);
    // Errors are kept as their kind, or as messages translated when read, so
    // they follow a language switch.
    void retranslate();
    // The window is gone: no more diagrams are drawn, and the running mmdc
    // are stopped, so the app can end.
    void stopDiagrams();

signals:
    void filePathChanged();
    void errorTextChanged();
    void loadingChanged();
    void zoomChanged();
    void outlineOpenChanged();
    // The view scrolls this row to the top.
    void anchorRequested(int row);
    // The diagrams were asked for again, in document order; the blocks in
    // view say so again to come first.
    void diagramsRequested();

private:
    enum class Error { None, NotFound, Unreadable, NotAFile, TooLarge, Removed, NoPicker, PickerFailed };

    void load(bool keepPosition);
    void finishLoad(const DocumentLoader::Result &result, bool keepPosition);
    void showLoadFailure(const DocumentLoader::Result &result, bool keepPosition);
    void showDocument(const DocumentLoader::Result &result, bool keepPosition);
    QHash<QString, ImageInfo> withRemoteImageProgress(QHash<QString, ImageInfo> images) const;
    static Error errorOf(DocumentLoader::Failure failure);
    // The table of contents and the search follow the blocks.
    void blocksChanged(bool newDocument);
    void recolorCode();
    void requestDiagrams();
    void showDiagram(const QString &key, const DiagramInfo &diagram);
    void showRemoteImage(const QUrl &url, const QUrl &localFile);
    void failRemoteImage(const QUrl &url, const DeferredMessage &message);
    void updateRemoteImages(const QUrl &url, const std::function<void(ImageInfo &)> &update);
    void setError(Error error, const QString &detail = {});
    void setLoading(bool loading);
    void saveOutlineOpen();
    void jumpToAnchor(const QString &anchor);
    QString documentDirectory() const;

    FilePicker *m_picker;
    BlockModel m_model;
    OutlineModel m_outline;
    DocumentSearch m_search{&m_model};
    ReaderPanels m_panels{&m_model, &m_search};
    Parser m_parser = &Backend::plainTextParser;
    UrlOpener m_urlOpener;
    QString m_filePath;
    Error m_error = Error::None;
    QString m_errorDetail;
    bool m_loading = false;
    qreal m_zoom = 1.0;
    // Bumped per load, so a slow read that a newer one replaced is dropped.
    int m_generation = 0;
    // The #fragment of a link into another file, applied once it has loaded.
    QString m_pendingAnchor;
    QVariantMap m_palette;
    // A palette that changed while a load was under way colors once it is in.
    bool m_recolorAfterLoad = false;
    QString m_imageCache;
    QString m_settingsFile;
    FileWatcher m_watcher;
    MermaidRenderer m_mermaid;
    // Which diagram source each pending render key belongs to.
    QHash<QString, QString> m_diagramSources;
    RemoteImageLoader m_images;
    // Only ever used on m_pool's one thread, where a job sets its palette and
    // colors every block in one go.
    CodeHighlighter m_highlighter;
    // Declared last, so it is destroyed first: its destructor waits for the
    // running job, which still uses m_highlighter.
    QThreadPool m_pool;
};
