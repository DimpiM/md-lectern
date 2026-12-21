#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QSize>
#include <QString>

#include "block.h"

// The document's blocks as a list model, one row per block, so the view's
// ListView creates only the rows on screen. Every field of Block is a role;
// a few roles are derived for the view (the block kind as a word, an image's
// resolved URL, the text direction, the next block's kind for spacing, and a
// table's cells in one flat list for a grid, a local image's size).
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
        TableCellsRole,
        ImageSizeRole,
    };

    explicit BlockModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The folder relative image sources are resolved against.
    void setDocumentDirectory(const QString &directory);

    // Replaces every block: for a newly opened document.
    void setBlocks(const BlockList &blocks);
    // Replaces the blocks, but reports only the rows that changed, so a view
    // reloading the same document keeps its place instead of jumping to the top.
    void updateBlocks(const BlockList &blocks);

    const BlockList &blocks() const { return m_blocks; }
    // Each local image's size in pixels, by its source as written, read in
    // the background before the view needs it: the view gives an image its
    // final height before it has loaded, so nothing below it jumps, and never
    // draws a small image larger than it is.
    void setImageSizes(const QHash<QString, QSize> &sizes);

    // The row of the heading with this anchor, or -1.
    int rowOfAnchor(const QString &anchor) const;

    // Whether two blocks show the same thing.
    static bool sameBlock(const Block &a, const Block &b);
    static QString kindName(BlockType type);
    // Where an image's source points: a remote URL as written, a local one
    // against the document's folder, and nothing for other schemes.
    static QUrl resolveImage(const QString &source, const QString &documentDirectory);
    static bool isRemoteImage(const QString &source);

signals:
    void countChanged();

private:
    static QVariantList tableCells(const Block &block);

    BlockList m_blocks;
    QString m_documentDirectory;
    QHash<QString, QSize> m_imageSizes;
};
