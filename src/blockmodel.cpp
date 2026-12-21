#include "blockmodel.h"

#include <QUrl>
#include <utility>

#include "richtext.h"

namespace {

// The next kind for a list item that begins a list of its own.
const QString newListKind = QStringLiteral("newList");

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
        {NextQuoteDepthRole, "nextQuoteDepth"},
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

// What follows a block, for the gap below it. A list item that opens another
// list at the same depth or shallower starts something new; one that opens a
// nested list continues the item above it.
QString BlockModel::nextKindName(const Block &block, const Block &next) {
    const bool opensNestedList = block.type == BlockType::ListItem && next.listDepth > block.listDepth;
    if (next.type == BlockType::ListItem && next.listStart && !opensNestedList)
        return newListKind;
    return kindName(next.type);
}

QVariant BlockModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const Block &block = m_blocks.at(index.row());
    switch (role) {
    case KindRole:
        return kindName(block.type);
    case RichTextRole:
        return markedRichText(block, index.row());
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
        return markedCode(block, index.row());
    case DiagramUrlRole:
        return m_diagrams.value(block.plainText).svg;
    case DiagramErrorRole: {
        const DeferredMessage error = m_diagrams.value(block.plainText).error;
        return error ? error() : QString();
    }
    case RightToLeftRole:
        return block.plainText.isRightToLeft();
    case NextKindRole:
        return index.row() + 1 < m_blocks.size() ? nextKindName(block, m_blocks.at(index.row() + 1)) : QString();
    case NextQuoteDepthRole:
        return index.row() + 1 < m_blocks.size() ? m_blocks.at(index.row() + 1).quoteDepth : 0;
    case TableCellsRole:
        return tableCells(block, index.row());
    default:
        return {};
    }
}

// Header and body cells row by row, each with its row (-1 for the header)
// and column, so a grid lays them out with one repeater. Matches are counted
// on through the cells in the order the table's plain text has them.
QVariantList BlockModel::tableCells(const Block &block, int blockRow) const {
    QVariantList cells;
    const int current = currentOccurrenceIn(blockRow);
    int occurrences = 0;
    auto addRow = [&](const QStringList &texts, int row) {
        for (qsizetype column = 0; column < texts.size(); ++column) {
            QString text = texts[column];
            if (!m_searchQuery.isEmpty()) {
                const int count = TextSearch::countMatches(TextSearch::visibleText(text), m_searchQuery);
                if (count > 0)
                    text = TextSearch::markMatches(text, m_searchQuery, current, occurrences);
                occurrences += count;
            }
            cells << QVariantMap{{"text", text}, {"row", row}, {"column", int(column)}};
        }
    };
    const QList<QStringList> grid = TextSearch::tableGrid(block);
    for (qsizetype row = 0; row < grid.size(); ++row)
        addRow(grid[row], int(row) - 1);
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
    const bool wasDrawn = !m_diagrams.value(source).svg.isEmpty();
    m_diagrams.insert(source, diagram);
    emitChanged(BlockType::Mermaid, [&source](const Block &block) { return block.plainText == source; },
                diagramRoles);
    if (wasDrawn != !diagram.svg.isEmpty())
        emit shownTextChanged();
}

QSet<QString> BlockModel::drawnDiagrams() const {
    QSet<QString> drawn;
    for (auto it = m_diagrams.cbegin(); it != m_diagrams.cend(); ++it)
        if (!it->svg.isEmpty())
            drawn.insert(it.key());
    return drawn;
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
        emit dataChanged(index(int(prefix - 1)), index(int(prefix - 1)), {NextKindRole, NextQuoteDepthRole});
    if (oldCount != newCount)
        emit countChanged();
    forgetUnusedDiagrams();
}

// Every saved edit of a diagram is a new source; the pictures of the old
// ones would otherwise pile up while the file is being worked on.
void BlockModel::forgetUnusedDiagrams() {
    QSet<QString> sources;
    for (const Block &block : std::as_const(m_blocks))
        if (block.type == BlockType::Mermaid)
            sources.insert(block.plainText);
    m_diagrams.removeIf([&sources](const auto &entry) { return !sources.contains(entry.key()); });
}

int BlockModel::currentOccurrenceIn(int row) const {
    return m_currentMatch.row == row ? m_currentMatch.occurrence : -1;
}

QString BlockModel::markedRichText(const Block &block, int row) const {
    if (m_searchQuery.isEmpty())
        return block.richText;
    return TextSearch::markMatches(block.richText, m_searchQuery, currentOccurrenceIn(row));
}

// Verbatim blocks show their colors once they are in, and their plain source
// until then. With a match to mark, the plain source becomes rich text too,
// escaped, in the same unstyled <pre> the highlighter writes.
QString BlockModel::markedCode(const Block &block, int row) const {
    QString code = block.type == BlockType::Code ? m_highlighted.value(codeKey(block)) : QString();
    if (m_searchQuery.isEmpty() || !block.plainText.contains(m_searchQuery, Qt::CaseInsensitive))
        return code;
    if (code.isEmpty())
        code = RichText::plainPre(block.plainText);
    return TextSearch::markMatches(code, m_searchQuery, currentOccurrenceIn(row));
}

void BlockModel::emitSearchChanged(int first, int last) {
    if (first < 0 || last < first || last >= m_blocks.size())
        return;
    emit dataChanged(index(first), index(last), {RichTextRole, HighlightedCodeRole, TableCellsRole});
}

void BlockModel::setSearch(const QString &query, const TextSearch::Match &current) {
    const bool queryChanged = query != m_searchQuery;
    const TextSearch::Match previous = std::exchange(m_currentMatch, current);
    m_searchQuery = query;
    if (queryChanged) {
        emitSearchChanged(0, int(m_blocks.size()) - 1);
        return;
    }
    if (!(previous == current)) {
        emitSearchChanged(previous.row, previous.row);
        emitSearchChanged(current.row, current.row);
    }
}

void BlockModel::setCurrentMatch(const TextSearch::Match &current) {
    setSearch(m_searchQuery, current);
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
        && a.listOrdered == b.listOrdered && a.listNumber == b.listNumber && a.listStart == b.listStart
        && a.taskState == b.taskState
        && a.quoteDepth == b.quoteDepth && a.codeLanguage == b.codeLanguage && a.tableHeader == b.tableHeader
        && a.tableRows == b.tableRows && a.tableAlignments == b.tableAlignments && a.imageSource == b.imageSource
        && a.imageAlt == b.imageAlt && a.imageTitle == b.imageTitle;
}
