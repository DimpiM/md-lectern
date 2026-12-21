#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QSize>
#include <QString>
#include <QUrl>
#include <utility>

#include "block.h"
#include "deferredmessage.h"
#include "imageresolver.h"
#include "textsearch.h"

// What the view needs to show the images with one source: the backend works
// it out in the background, so the view never touches the disk or the net.
struct ImageInfo {
    ImageLocation location;
    // What the Image item loads: the local file, the embedded data, or a web
    // image's cached copy. Empty while a web image waits for its click.
    QUrl shownUrl;
    // In pixels, read from the file's header before the view needs it.
    QSize size;
    bool loading = false;
    DeferredMessage error;
};

// A Mermaid diagram's picture, or why there is none.
struct DiagramInfo {
    QUrl svg;
    DeferredMessage error;
};

// A code block's colored rich text is the same for every block with the same
// language and source, so it is kept once by these two.
using CodeKey = std::pair<QString, QString>;

// The document's blocks as a list model, one row per block, so the view's
// ListView creates only the rows on screen. Every field of Block is a role;
// a few roles are derived for the view (the block kind as a word, an image's
// shown URL, size and state, the text direction, the next block's kind for
// spacing, a table's cells in one flat list for a grid, a code block's colors
// and a Mermaid block's picture). What the backend works out in the
// background (images, colors, diagrams) is kept by source rather than by row,
// so a reload that shifts rows keeps it.
class BlockModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Role {
        KindRole = Qt::UserRole + 1,
        RichTextRole,
        PlainTextRole,
        HeadingLevelRole,
        AnchorRole,
        ListDepthRole,
        ListOrderedRole,
        ListNumberRole,
        TaskStateRole,
        QuoteDepthRole,
        CodeLanguageRole,
        TableHeaderRole,
        TableRowsRole,
        TableAlignmentsRole,
        ImageSourceRole,
        ImageAltRole,
        ImageTitleRole,
        ImageUrlRole,
        ImageRemoteRole,
        RightToLeftRole,
        NextKindRole,
        NextQuoteDepthRole,
        TableCellsRole,
        ImageSizeRole,
        ImageHostRole,
        ImageLoadingRole,
        ImageErrorRole,
        HighlightedCodeRole,
        DiagramUrlRole,
        DiagramErrorRole,
    };

    explicit BlockModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Replaces every block: for a newly opened document.
    void setBlocks(const BlockList &blocks);
    // Replaces the blocks, but reports only the rows that changed, so a view
    // reloading the same document keeps its place instead of jumping to the top.
    void updateBlocks(const BlockList &blocks);

    const BlockList &blocks() const { return m_blocks; }
    // Every image by its source as written. The view gives an image its
    // final height before it has loaded, so nothing below it jumps, and never
    // draws a small image larger than it is.
    void setImages(const QHash<QString, ImageInfo> &images);
    void setImage(const QString &source, const ImageInfo &image);
    const QHash<QString, ImageInfo> &images() const { return m_images; }
    const QHash<QString, DiagramInfo> &diagrams() const { return m_diagrams; }

    // Code blocks' rich text; a block not in it shows its source uncolored.
    void setHighlightedCode(const QHash<CodeKey, QString> &highlighted);
    void setDiagram(const QString &source, const DiagramInfo &diagram);
    // The sources of the Mermaid diagrams shown as pictures, whose text the
    // reader doesn't see.
    QSet<QString> drawnDiagrams() const;

    // While a search is on, the text roles mark every match of the query,
    // and the current match more strongly. Marking happens as a row is read,
    // so only the rows on screen pay for it.
    void setSearch(const QString &query, const TextSearch::Match &current);
    void setCurrentMatch(const TextSearch::Match &current);

    // Messages are translated when read, so after a language switch the
    // rows showing one read it again.
    void retranslate();

    // The row of the heading with this anchor, or -1.
    int rowOfAnchor(const QString &anchor) const;

    // Whether two blocks show the same thing.
    static bool sameBlock(const Block &a, const Block &b);
    static QString kindName(BlockType type);
    static QString nextKindName(const Block &block, const Block &next);
    static CodeKey codeKey(const Block &block) { return {block.codeLanguage, block.plainText}; }
    static bool sameImage(const ImageInfo &a, const ImageInfo &b);

signals:
    void countChanged();
    // A block's text was replaced by a picture or came back: a search counts again.
    void shownTextChanged();

private:
    QVariantList tableCells(const Block &block, int row) const;
    QString markedRichText(const Block &block, int row) const;
    QString markedCode(const Block &block, int row) const;
    // The current match's occurrence if it is in this row, else -1.
    int currentOccurrenceIn(int row) const;
    void emitSearchChanged(int first, int last);
    void forgetUnusedDiagrams();
    // Reports the roles as changed for every row of this type that matches.
    template <typename Matches>
    void emitChanged(BlockType type, Matches matches, const QList<int> &roles);

    BlockList m_blocks;
    QHash<QString, ImageInfo> m_images;
    QHash<CodeKey, QString> m_highlighted;
    QHash<QString, DiagramInfo> m_diagrams;
    QString m_searchQuery;
    TextSearch::Match m_currentMatch;
};
