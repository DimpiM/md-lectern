#include "blockmodel.h"

#include <QUrl>
#include <utility>

namespace {

// Qt's own alignment flags, so the view hands them to a Text as they are.
int textAlignment(ColumnAlignment alignment) {
    switch (alignment) {
    case ColumnAlignment::Center:
        return Qt::AlignHCenter;
    case ColumnAlignment::Right:
        return Qt::AlignRight;
    case ColumnAlignment::Default:
    case ColumnAlignment::Left:
        break;
    }
    return Qt::AlignLeft;
}

QString taskName(TaskState state) {
    switch (state) {
    case TaskState::Open:
        return "open";
    case TaskState::Done:
        return "done";
    case TaskState::None:
        break;
    }
    return {};
}

} // namespace

BlockModel::BlockModel(QObject *parent) : QAbstractListModel(parent) {}

int BlockModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_blocks.size());
}

QHash<int, QByteArray> BlockModel::roleNames() const {
    return {
        {KindRole, "kind"},
        {RichTextRole, "richText"},
        {PlainTextRole, "plainText"},
        {HeadingLevelRole, "headingLevel"},
        {AnchorRole, "anchor"},
        {ListDepthRole, "listDepth"},
        {ListOrderedRole, "listOrdered"},
        {ListNumberRole, "listNumber"},
        {TaskStateRole, "taskState"},
        {QuoteDepthRole, "quoteDepth"},
        {CodeLanguageRole, "codeLanguage"},
        {TableHeaderRole, "tableHeader"},
        {TableRowsRole, "tableRows"},
        {TableAlignmentsRole, "tableAlignments"},
        {ImageSourceRole, "imageSource"},
        {ImageAltRole, "imageAlt"},
        {ImageTitleRole, "imageTitle"},
        {ImageUrlRole, "imageUrl"},
        {ImageRemoteRole, "imageRemote"},
        {RightToLeftRole, "rightToLeft"},
        {NextKindRole, "nextKind"},
        {TableCellsRole, "tableCells"},
        {ImageSizeRole, "imageSize"},
        {ImageHostRole, "imageHost"},
        {ImageLoadingRole, "imageLoading"},
        {ImageErrorRole, "imageError"},
        {HighlightedCodeRole, "highlightedCode"},
        {DiagramUrlRole, "diagramUrl"},
        {DiagramErrorRole, "diagramError"},
    };
}

QString BlockModel::kindName(BlockType type) {
    switch (type) {
    case BlockType::Heading:
        return "heading";
    case BlockType::Paragraph:
        return "paragraph";
    case BlockType::ListItem:
        return "listItem";
    case BlockType::Code:
        return "code";
    case BlockType::Mermaid:
        return "mermaid";
    case BlockType::Table:
        return "table";
    case BlockType::Image:
        return "image";
    case BlockType::Rule:
        return "rule";
    case BlockType::Html:
        return "html";
    }
    return "paragraph";
}

QVariant BlockModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const Block &block = m_blocks.at(index.row());
    switch (role) {
    case KindRole:
        return kindName(block.type);
    case RichTextRole:
        return block.richText;
    case PlainTextRole:
        return block.plainText;
    case HeadingLevelRole:
        return block.headingLevel;
    case AnchorRole:
        return block.anchor;
    case ListDepthRole:
        return block.listDepth;
    case ListOrderedRole:
        return block.listOrdered;
    case ListNumberRole:
        return block.listNumber;
    case TaskStateRole:
        return taskName(block.taskState);
    case QuoteDepthRole:
        return block.quoteDepth;
    case CodeLanguageRole:
        return block.codeLanguage;
    case TableHeaderRole:
        return block.tableHeader;
    case TableRowsRole: {
        QVariantList rows;
        rows.reserve(block.tableRows.size());
        for (const QStringList &row : block.tableRows)
            rows << row;
        return rows;
    }
    case TableAlignmentsRole: {
        QVariantList alignments;
        alignments.reserve(block.tableAlignments.size());
        for (const ColumnAlignment alignment : block.tableAlignments)
            alignments << textAlignment(alignment);
        return alignments;
    }
    case ImageSourceRole:
        return block.imageSource;
    case ImageAltRole:
        return block.imageAlt;
    case ImageTitleRole:
        return block.imageTitle;
    case ImageUrlRole:
        return m_images.value(block.imageSource).shownUrl;
    case ImageRemoteRole:
        return m_images.value(block.imageSource).location.kind == ImageLocation::Kind::Remote;
    case ImageSizeRole:
        return m_images.value(block.imageSource).size;
    case ImageHostRole:
        return m_images.value(block.imageSource).location.url.host();
    case ImageLoadingRole:
        return m_images.value(block.imageSource).loading;
    case ImageErrorRole: {
        const DeferredMessage error = m_images.value(block.imageSource).error;
        return error ? error() : QString();
    }
    case HighlightedCodeRole:
        return m_highlighted.value(codeKey(block));
    case DiagramUrlRole:
        return m_diagrams.value(block.plainText).svg;
    case DiagramErrorRole: {
        const DeferredMessage error = m_diagrams.value(block.plainText).error;
        return error ? error() : QString();
    }
    case RightToLeftRole:
        return block.plainText.isRightToLeft();
    case NextKindRole:
        return index.row() + 1 < m_blocks.size() ? kindName(m_blocks.at(index.row() + 1).type) : QString();
    case TableCellsRole:
        return tableCells(block);
    default:
        return {};
    }
}

// Header and body cells row by row, each with its row (-1 for the header)
// and column, so a grid lays them out with one repeater.
QVariantList BlockModel::tableCells(const Block &block) {
    QVariantList cells;
    auto addRow = [&cells](const QStringList &texts, int row) {
        for (qsizetype column = 0; column < texts.size(); ++column)
            cells << QVariantMap{{"text", texts[column]}, {"row", row}, {"column", int(column)}};
    };
    addRow(block.tableHeader, -1);
    for (qsizetype row = 0; row < block.tableRows.size(); ++row) {
        // A short row still fills the grid, or every later cell shifts left.
        QStringList texts = block.tableRows[row];
        while (texts.size() < block.tableHeader.size())
            texts << QString();
        addRow(texts.mid(0, block.tableHeader.size()), int(row));
    }
    return cells;
}

namespace {
const QList<int> imageRoles{BlockModel::ImageUrlRole, BlockModel::ImageRemoteRole, BlockModel::ImageSizeRole,
                            BlockModel::ImageHostRole, BlockModel::ImageLoadingRole, BlockModel::ImageErrorRole};
const QList<int> diagramRoles{BlockModel::DiagramUrlRole, BlockModel::DiagramErrorRole};
} // namespace

template <typename Matches>
void BlockModel::emitChanged(BlockType type, Matches matches, const QList<int> &roles) {
    for (qsizetype row = 0; row < m_blocks.size(); ++row)
        if (m_blocks[row].type == type && matches(m_blocks[row]))
            emit dataChanged(index(int(row)), index(int(row)), roles);
}

void BlockModel::setImages(const QHash<QString, ImageInfo> &images) {
    const QHash<QString, ImageInfo> old = std::exchange(m_images, images);
    emitChanged(
        BlockType::Image,
        [&](const Block &block) { return !sameImage(old.value(block.imageSource), images.value(block.imageSource)); },
        imageRoles);
}

bool BlockModel::sameImage(const ImageInfo &a, const ImageInfo &b) {
    const QString errorA = a.error ? a.error() : QString(), errorB = b.error ? b.error() : QString();
    return a.location.kind == b.location.kind && a.location.url == b.location.url && a.shownUrl == b.shownUrl
        && a.size == b.size && a.loading == b.loading && errorA == errorB;
}

void BlockModel::setImage(const QString &source, const ImageInfo &image) {
    m_images.insert(source, image);
    emitChanged(BlockType::Image, [&source](const Block &block) { return block.imageSource == source; }, imageRoles);
}

void BlockModel::setHighlightedCode(const QHash<CodeKey, QString> &highlighted) {
    const QHash<CodeKey, QString> old = std::exchange(m_highlighted, highlighted);
    emitChanged(BlockType::Code,
                [&](const Block &block) { return old.value(codeKey(block)) != highlighted.value(codeKey(block)); },
                {HighlightedCodeRole});
}

void BlockModel::setDiagram(const QString &source, const DiagramInfo &diagram) {
    m_diagrams.insert(source, diagram);
    emitChanged(BlockType::Mermaid, [&source](const Block &block) { return block.plainText == source; },
                diagramRoles);
}

void BlockModel::retranslate() {
    auto hasImageError = [this](const Block &block) { return bool(m_images.value(block.imageSource).error); };
    auto hasDiagramError = [this](const Block &block) { return bool(m_diagrams.value(block.plainText).error); };
    emitChanged(BlockType::Image, hasImageError, {ImageErrorRole});
    emitChanged(BlockType::Mermaid, hasDiagramError, {DiagramErrorRole});
}

void BlockModel::setBlocks(const BlockList &blocks) {
    const bool countChanges = blocks.size() != m_blocks.size();
    beginResetModel();
    m_blocks = blocks;
    // Another document's diagrams; its own are asked for once it is shown.
    m_diagrams.clear();
    endResetModel();
    if (countChanges)
        emit countChanged();
}

// A reload usually changes a few blocks in one place. Keep the unchanged
// blocks at both ends as they are, replace the changed middle row by row, and
// insert or remove only what is left over.
void BlockModel::updateBlocks(const BlockList &blocks) {
    const qsizetype oldCount = m_blocks.size(), newCount = blocks.size();
    qsizetype prefix = 0;
    while (prefix < oldCount && prefix < newCount && sameBlock(m_blocks[prefix], blocks[prefix]))
        ++prefix;
    qsizetype suffix = 0;
    while (suffix < oldCount - prefix && suffix < newCount - prefix
           && sameBlock(m_blocks[oldCount - 1 - suffix], blocks[newCount - 1 - suffix]))
        ++suffix;

    const qsizetype oldMiddle = oldCount - prefix - suffix, newMiddle = newCount - prefix - suffix;
    const qsizetype replaced = std::min(oldMiddle, newMiddle);
    for (qsizetype i = prefix; i < prefix + replaced; ++i)
        m_blocks[i] = blocks[i];
    if (replaced > 0)
        emit dataChanged(index(int(prefix)), index(int(prefix + replaced - 1)));

    const int first = int(prefix + replaced);
    if (newMiddle > oldMiddle) {
        beginInsertRows({}, first, int(prefix + newMiddle - 1));
        // Everything around the inserted rows already matches.
        m_blocks = blocks;
        endInsertRows();
    } else if (oldMiddle > newMiddle) {
        beginRemoveRows({}, first, int(prefix + oldMiddle - 1));
        m_blocks = blocks;
        endRemoveRows();
    }
    // The row before the change may now be followed by another kind of block.
    if (prefix > 0 && (oldMiddle > 0 || newMiddle > 0))
        emit dataChanged(index(int(prefix - 1)), index(int(prefix - 1)), {NextKindRole});
    if (oldCount != newCount)
        emit countChanged();
}

int BlockModel::rowOfAnchor(const QString &anchor) const {
    if (anchor.isEmpty())
        return -1;
    for (qsizetype row = 0; row < m_blocks.size(); ++row)
        if (m_blocks[row].type == BlockType::Heading && m_blocks[row].anchor == anchor)
            return int(row);
    return -1;
}

bool BlockModel::sameBlock(const Block &a, const Block &b) {
    return a.type == b.type && a.richText == b.richText && a.plainText == b.plainText
        && a.headingLevel == b.headingLevel && a.anchor == b.anchor && a.listDepth == b.listDepth
        && a.listOrdered == b.listOrdered && a.listNumber == b.listNumber && a.taskState == b.taskState
        && a.quoteDepth == b.quoteDepth && a.codeLanguage == b.codeLanguage && a.tableHeader == b.tableHeader
        && a.tableRows == b.tableRows && a.tableAlignments == b.tableAlignments && a.imageSource == b.imageSource
        && a.imageAlt == b.imageAlt && a.imageTitle == b.imageTitle;
}
