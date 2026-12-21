#include "markdownparser.h"

#include <QDebug>

#include <md4c.h>

#include "headinganchors.h"
#include "richtext.h"

namespace {

// GitHub's dialect without footnotes and admonitions (see the header), and
// with raw HTML still recognized, so it can be shown as text instead of
// being parsed as Markdown.
constexpr unsigned dialectFlags = MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_TABLES
                                  | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS;

const QString mermaidLanguage = QStringLiteral("mermaid");
const QString lineBreakTag = QStringLiteral("<br>");
const QString paragraphBreakTag = QStringLiteral("<br><br>");
const QString paragraphBreakText = QStringLiteral("\n\n");
const QChar tableCellSeparator(QLatin1Char('\t'));
const QChar tableRowSeparator(QLatin1Char('\n'));

QString fromUtf8(const MD_CHAR *text, MD_SIZE size) {
    return QString::fromUtf8(text, qsizetype(size));
}

// An attribute (a link target, an image title) with its entities decoded.
QString attributeText(const MD_ATTRIBUTE &attribute) {
    // An attribute that is not there at all (the language of an indented code
    // block) has null offsets, despite the header promising substr_offsets[0].
    QString result;
    if (attribute.size == 0 || attribute.substr_offsets == nullptr)
        return result;
    for (int part = 0; attribute.substr_offsets[part] < attribute.size; ++part) {
        const MD_OFFSET begin = attribute.substr_offsets[part];
        const MD_OFFSET end = attribute.substr_offsets[part + 1];
        const QString text = fromUtf8(attribute.text + begin, end - begin);
        switch (attribute.substr_types[part]) {
        case MD_TEXT_ENTITY:
            result += RichText::decodeEntity(text);
            break;
        case MD_TEXT_NULLCHAR:
            result += QChar(QChar::ReplacementCharacter);
            break;
        default:
            result += text;
            break;
        }
    }
    return result;
}

bool hasScheme(const QString &href) {
    const qsizetype colon = href.indexOf(QLatin1Char(':'));
    const qsizetype slash = href.indexOf(QLatin1Char('/'));
    return colon > 0 && (slash < 0 || colon < slash);
}

// Marks that end a sentence rather than an address. md4c 0.6.0 keeps them in
// a bare autolink ("https://example.org/page." links to "page."); GitHub
// leaves them out, and so does the reader.
const QString autolinkTrailingMarks = QStringLiteral(".,:;!?*_~");

qsizetype trailingMarkCount(const QString &href) {
    qsizetype count = 0;
    while (count < href.size() && autolinkTrailingMarks.contains(href.at(href.size() - 1 - count)))
        ++count;
    return count;
}

// The part of an autolink's text that belongs after the link, not in it.
QString autolinkTail(const MD_SPAN_A_DETAIL &detail) {
    if (!detail.is_autolink)
        return {};
    const QString href = attributeText(detail.href);
    return href.right(trailingMarkCount(href));
}

// md4c reports a bare "www.example.org" or "name@example.org" autolink
// without the scheme it implies; GitHub links them as http and mailto.
QString linkTarget(const MD_SPAN_A_DETAIL &detail) {
    QString href = attributeText(detail.href);
    if (detail.is_autolink)
        href.chop(trailingMarkCount(href));
    if (!detail.is_autolink || hasScheme(href))
        return href;
    if (href.contains(QLatin1Char('@')))
        return QStringLiteral("mailto:") + href;
    return QStringLiteral("http://") + href;
}

ColumnAlignment columnAlignment(MD_ALIGN align) {
    switch (align) {
    case MD_ALIGN_LEFT:
        return ColumnAlignment::Left;
    case MD_ALIGN_CENTER:
        return ColumnAlignment::Center;
    case MD_ALIGN_RIGHT:
        return ColumnAlignment::Right;
    default:
        return ColumnAlignment::Default;
    }
}

TaskState taskState(const MD_BLOCK_LI_DETAIL &detail) {
    if (!detail.is_task)
        return TaskState::None;
    return detail.task_mark == ' ' ? TaskState::Open : TaskState::Done;
}

QString withoutFinalNewline(const QString &text) {
    return text.endsWith(QLatin1Char('\n')) ? text.chopped(1) : text;
}

struct OpenLink {
    bool isSafe = false;
    // Sentence marks md4c put inside an autolink, moved out when it closes.
    QString tail;
};

struct ListLevel {
    bool ordered = false;
    int nextNumber = 0;
    bool hasItems = false;
};

// What the text md4c reports is collected for right now.
enum class Leaf {
    None,
    // Rich and plain text of a paragraph, heading or list item.
    Inline,
    // The source of a code or HTML block, kept exactly as written.
    Verbatim,
    TableCell,
};

// Receives md4c's callbacks for one document and builds its flat block list.
// md4c reports a tree (a list holds items, an item holds paragraphs and
// lists); the builder keeps the open containers on a stack and writes their
// nesting into each block's depths instead.
class BlockBuilder {
public:
    void enterBlock(MD_BLOCKTYPE type, const void *detail);
    void leaveBlock(MD_BLOCKTYPE type);
    void enterSpan(MD_SPANTYPE type, const void *detail);
    void leaveSpan(MD_SPANTYPE type);
    void addText(MD_TEXTTYPE type, const QString &text);
    BlockList takeBlocks();

private:
    int appendBlock(BlockType type);
    void stampDepths(Block &block) const;
    bool listItemAcceptsText() const;

    void openParagraph();
    void openInlineLeaf(int blockIndex);
    void openHeading(const MD_BLOCK_H_DETAIL &detail);
    void openListItem(const MD_BLOCK_LI_DETAIL &detail);
    void openCode(const MD_BLOCK_CODE_DETAIL &detail);
    void openVerbatimLeaf(int blockIndex);
    void openTableCell(MD_BLOCKTYPE type, const MD_BLOCK_TD_DETAIL &detail);
    void closeHeading();
    void closeTableRow();
    void closeTable();

    void commitLeaf();
    void commitInline();
    void commitVerbatim();
    void commitTableCell();
    void flushImages();

    void appendInline(const QString &text);
    void openLink(const MD_SPAN_A_DETAIL &detail);
    void closeLink();
    void openImage(const MD_SPAN_IMG_DETAIL &detail);
    void closeImage();

    BlockList m_blocks;
    HeadingAnchors m_anchors;

    // Open QUOTE, UL, OL and LI blocks, innermost last.
    QList<MD_BLOCKTYPE> m_containers;
    QList<ListLevel> m_lists;
    QList<int> m_openListItems;
    int m_quoteDepth = 0;

    Leaf m_leaf = Leaf::None;
    int m_leafBlock = -1;
    QString m_rich;
    QString m_plain;
    QList<OpenLink> m_openLinks;

    // Images nest (alt text may hold another image); only the outermost one
    // becomes a block, and all text inside it is its alt text.
    int m_imageDepth = 0;
    Block m_image;
    QString m_imageAlt;
    QList<Block> m_pendingImages;

    int m_tableBlock = -1;
    bool m_inTableHead = false;
    QStringList m_rowCells;
    QStringList m_rowPlainCells;
    QStringList m_tablePlainRows;
};

void BlockBuilder::enterBlock(MD_BLOCKTYPE type, const void *detail) {
    // A block opening inside a list item ends the item's own text, so the
    // item and its images come before what the block holds.
    if (m_leaf == Leaf::Inline) {
        commitLeaf();
        flushImages();
    }
    switch (type) {
    case MD_BLOCK_QUOTE:
        ++m_quoteDepth;
        m_containers.append(type);
        break;
    case MD_BLOCK_UL:
        m_lists.append({false, 0});
        m_containers.append(type);
        break;
    case MD_BLOCK_OL:
        m_lists.append({true, int(static_cast<const MD_BLOCK_OL_DETAIL *>(detail)->start)});
        m_containers.append(type);
        break;
    case MD_BLOCK_LI:
        openListItem(*static_cast<const MD_BLOCK_LI_DETAIL *>(detail));
        break;
    case MD_BLOCK_HR:
        appendBlock(BlockType::Rule);
        break;
    case MD_BLOCK_H:
        openHeading(*static_cast<const MD_BLOCK_H_DETAIL *>(detail));
        break;
    case MD_BLOCK_CODE:
        openCode(*static_cast<const MD_BLOCK_CODE_DETAIL *>(detail));
        break;
    case MD_BLOCK_HTML:
        openVerbatimLeaf(appendBlock(BlockType::Html));
        break;
    case MD_BLOCK_P:
        openParagraph();
        break;
    case MD_BLOCK_TABLE:
        m_tableBlock = appendBlock(BlockType::Table);
        break;
    case MD_BLOCK_THEAD:
        m_inTableHead = true;
        break;
    case MD_BLOCK_TBODY:
        m_inTableHead = false;
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        openTableCell(type, *static_cast<const MD_BLOCK_TD_DETAIL *>(detail));
        break;
    default:
        break;
    }
}

void BlockBuilder::leaveBlock(MD_BLOCKTYPE type) {
    switch (type) {
    case MD_BLOCK_QUOTE:
        --m_quoteDepth;
        m_containers.removeLast();
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        m_lists.removeLast();
        m_containers.removeLast();
        break;
    case MD_BLOCK_LI:
        commitLeaf();
        flushImages();
        m_openListItems.removeLast();
        m_containers.removeLast();
        break;
    case MD_BLOCK_H:
        closeHeading();
        break;
    case MD_BLOCK_P:
        commitLeaf();
        flushImages();
        break;
    case MD_BLOCK_CODE:
    case MD_BLOCK_HTML:
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        commitLeaf();
        break;
    case MD_BLOCK_TR:
        closeTableRow();
        break;
    case MD_BLOCK_TABLE:
        closeTable();
        break;
    default:
        break;
    }
}

void BlockBuilder::enterSpan(MD_SPANTYPE type, const void *detail) {
    if (type == MD_SPAN_IMG) {
        if (m_imageDepth++ == 0)
            openImage(*static_cast<const MD_SPAN_IMG_DETAIL *>(detail));
        return;
    }
    if (m_imageDepth > 0)
        return;
    if (m_leaf == Leaf::None)
        openParagraph();
    switch (type) {
    case MD_SPAN_EM:
        m_rich += QStringLiteral("<i>");
        break;
    case MD_SPAN_STRONG:
        m_rich += QStringLiteral("<b>");
        break;
    case MD_SPAN_DEL:
        m_rich += QStringLiteral("<s>");
        break;
    case MD_SPAN_CODE:
        m_rich += RichText::codeOpenTag;
        break;
    case MD_SPAN_A:
        openLink(*static_cast<const MD_SPAN_A_DETAIL *>(detail));
        break;
    default:
        break;
    }
}

void BlockBuilder::leaveSpan(MD_SPANTYPE type) {
    if (type == MD_SPAN_IMG) {
        if (--m_imageDepth == 0)
            closeImage();
        return;
    }
    if (m_imageDepth > 0)
        return;
    switch (type) {
    case MD_SPAN_EM:
        m_rich += QStringLiteral("</i>");
        break;
    case MD_SPAN_STRONG:
        m_rich += QStringLiteral("</b>");
        break;
    case MD_SPAN_DEL:
        m_rich += QStringLiteral("</s>");
        break;
    case MD_SPAN_CODE:
        m_rich += QStringLiteral("</code>");
        break;
    case MD_SPAN_A:
        closeLink();
        break;
    default:
        break;
    }
}

void BlockBuilder::addText(MD_TEXTTYPE type, const QString &text) {
    if (m_leaf == Leaf::Verbatim) {
        m_plain += text;
        return;
    }
    const bool isLineBreak = type == MD_TEXT_BR || type == MD_TEXT_SOFTBR;
    if (m_imageDepth > 0) {
        if (isLineBreak)
            m_imageAlt += QLatin1Char(' ');
        else
            m_imageAlt += type == MD_TEXT_ENTITY ? RichText::decodeEntity(text) : text;
        return;
    }
    if (m_leaf == Leaf::None)
        openParagraph();
    switch (type) {
    case MD_TEXT_BR:
        m_rich += lineBreakTag;
        m_plain += QLatin1Char('\n');
        break;
    case MD_TEXT_SOFTBR:
        appendInline(QStringLiteral(" "));
        break;
    case MD_TEXT_ENTITY:
        appendInline(RichText::decodeEntity(text));
        break;
    case MD_TEXT_NULLCHAR:
        appendInline(QString(QChar(QChar::ReplacementCharacter)));
        break;
    default:
        // Normal text, code span text and inline HTML alike: inline HTML is
        // shown as the text the author typed, never interpreted.
        appendInline(text);
        break;
    }
}

BlockList BlockBuilder::takeBlocks() {
    commitLeaf();
    flushImages();
    return std::move(m_blocks);
}

int BlockBuilder::appendBlock(BlockType type) {
    Block block;
    block.type = type;
    stampDepths(block);
    m_blocks.append(block);
    return int(m_blocks.size()) - 1;
}

void BlockBuilder::stampDepths(Block &block) const {
    block.quoteDepth = m_quoteDepth;
    block.listDepth = int(m_lists.size());
}

// A list item takes the text that follows it only while nothing else has been
// written after it and no quote has opened inside it.
bool BlockBuilder::listItemAcceptsText() const {
    return !m_containers.isEmpty() && m_containers.last() == MD_BLOCK_LI
           && m_openListItems.last() == m_blocks.size() - 1;
}

void BlockBuilder::openParagraph() {
    if (listItemAcceptsText())
        openInlineLeaf(m_openListItems.last());
    else
        openInlineLeaf(appendBlock(BlockType::Paragraph));
}

void BlockBuilder::openInlineLeaf(int blockIndex) {
    m_leaf = Leaf::Inline;
    m_leafBlock = blockIndex;
}

void BlockBuilder::openHeading(const MD_BLOCK_H_DETAIL &detail) {
    const int index = appendBlock(BlockType::Heading);
    m_blocks[index].headingLevel = int(detail.level);
    openInlineLeaf(index);
}

void BlockBuilder::openListItem(const MD_BLOCK_LI_DETAIL &detail) {
    const int index = appendBlock(BlockType::ListItem);
    Block &item = m_blocks[index];
    ListLevel &level = m_lists.last();
    item.listOrdered = level.ordered;
    if (level.ordered)
        item.listNumber = level.nextNumber++;
    item.listStart = !level.hasItems;
    level.hasItems = true;
    item.taskState = taskState(detail);
    m_openListItems.append(index);
    m_containers.append(MD_BLOCK_LI);
}

void BlockBuilder::openCode(const MD_BLOCK_CODE_DETAIL &detail) {
    const QString language = attributeText(detail.lang);
    const bool isMermaid = language.compare(mermaidLanguage, Qt::CaseInsensitive) == 0;
    const int index = appendBlock(isMermaid ? BlockType::Mermaid : BlockType::Code);
    m_blocks[index].codeLanguage = language;
    openVerbatimLeaf(index);
}

void BlockBuilder::openVerbatimLeaf(int blockIndex) {
    m_leaf = Leaf::Verbatim;
    m_leafBlock = blockIndex;
}

void BlockBuilder::openTableCell(MD_BLOCKTYPE type, const MD_BLOCK_TD_DETAIL &detail) {
    if (type == MD_BLOCK_TH)
        m_blocks[m_tableBlock].tableAlignments.append(columnAlignment(detail.align));
    m_leaf = Leaf::TableCell;
}

void BlockBuilder::closeHeading() {
    const int index = m_leafBlock;
    commitLeaf();
    m_blocks[index].anchor = m_anchors.claim(m_blocks[index].plainText);
    flushImages();
}

void BlockBuilder::closeTableRow() {
    Block &table = m_blocks[m_tableBlock];
    if (m_inTableHead)
        table.tableHeader = m_rowCells;
    else
        table.tableRows.append(m_rowCells);
    m_tablePlainRows.append(m_rowPlainCells.join(tableCellSeparator));
    m_rowCells.clear();
    m_rowPlainCells.clear();
}

void BlockBuilder::closeTable() {
    m_blocks[m_tableBlock].plainText = m_tablePlainRows.join(tableRowSeparator);
    m_tablePlainRows.clear();
    m_tableBlock = -1;
    m_inTableHead = false;
    flushImages();
}

void BlockBuilder::commitLeaf() {
    switch (m_leaf) {
    case Leaf::Inline:
        commitInline();
        break;
    case Leaf::Verbatim:
        commitVerbatim();
        break;
    case Leaf::TableCell:
        commitTableCell();
        break;
    case Leaf::None:
        return;
    }
    m_rich.clear();
    m_plain.clear();
    m_openLinks.clear();
    m_leaf = Leaf::None;
    m_leafBlock = -1;
}

void BlockBuilder::commitInline() {
    Block &block = m_blocks[m_leafBlock];
    // Only a list item collects more than one paragraph.
    if (!block.richText.isEmpty() && !m_rich.isEmpty()) {
        block.richText += paragraphBreakTag;
        block.plainText += paragraphBreakText;
    }
    block.richText += m_rich;
    block.plainText += m_plain;
}

void BlockBuilder::commitVerbatim() {
    m_blocks[m_leafBlock].plainText = withoutFinalNewline(m_plain);
}

void BlockBuilder::commitTableCell() {
    m_rowCells.append(m_rich);
    m_rowPlainCells.append(m_plain);
}

void BlockBuilder::flushImages() {
    if (m_pendingImages.isEmpty())
        return;
    const bool imagesOnlyParagraph = !m_blocks.isEmpty()
                                     && m_blocks.last().type == BlockType::Paragraph
                                     && m_blocks.last().plainText.trimmed().isEmpty();
    if (imagesOnlyParagraph)
        m_blocks.removeLast();
    m_blocks.append(m_pendingImages);
    m_pendingImages.clear();
}

void BlockBuilder::appendInline(const QString &text) {
    m_rich += RichText::escape(text);
    m_plain += text;
}

void BlockBuilder::openLink(const MD_SPAN_A_DETAIL &detail) {
    const QString href = linkTarget(detail);
    const bool isSafe = RichText::isSafeLinkTarget(href);
    if (isSafe)
        m_rich += QStringLiteral("<a href=\"%1\">").arg(RichText::escape(href));
    m_openLinks.append({isSafe, autolinkTail(detail)});
}

void BlockBuilder::closeLink() {
    if (m_openLinks.isEmpty())
        return;
    const OpenLink link = m_openLinks.takeLast();
    if (!link.isSafe)
        return;
    const QString escapedTail = RichText::escape(link.tail);
    const bool moveTail = !escapedTail.isEmpty() && m_rich.endsWith(escapedTail);
    if (moveTail)
        m_rich.chop(escapedTail.size());
    m_rich += QStringLiteral("</a>");
    if (moveTail)
        m_rich += escapedTail;
}

void BlockBuilder::openImage(const MD_SPAN_IMG_DETAIL &detail) {
    m_image = Block();
    m_image.type = BlockType::Image;
    stampDepths(m_image);
    m_image.imageSource = attributeText(detail.src);
    m_image.imageTitle = attributeText(detail.title);
    m_imageAlt.clear();
}

void BlockBuilder::closeImage() {
    m_image.imageAlt = m_imageAlt;
    m_image.plainText = m_imageAlt;
    m_pendingImages.append(m_image);
}

BlockBuilder &builderOf(void *userdata) {
    return *static_cast<BlockBuilder *>(userdata);
}

int onEnterBlock(MD_BLOCKTYPE type, void *detail, void *userdata) {
    builderOf(userdata).enterBlock(type, detail);
    return 0;
}

int onLeaveBlock(MD_BLOCKTYPE type, void *, void *userdata) {
    builderOf(userdata).leaveBlock(type);
    return 0;
}

int onEnterSpan(MD_SPANTYPE type, void *detail, void *userdata) {
    builderOf(userdata).enterSpan(type, detail);
    return 0;
}

int onLeaveSpan(MD_SPANTYPE type, void *, void *userdata) {
    builderOf(userdata).leaveSpan(type);
    return 0;
}

int onText(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *userdata) {
    builderOf(userdata).addText(type, fromUtf8(text, size));
    return 0;
}

} // namespace

BlockList parseMarkdown(const QString &text) {
    const QByteArray utf8 = text.toUtf8();
    BlockBuilder builder;
    MD_PARSER parser{};
    parser.flags = dialectFlags;
    parser.enter_block = onEnterBlock;
    parser.leave_block = onLeaveBlock;
    parser.enter_span = onEnterSpan;
    parser.leave_span = onLeaveSpan;
    parser.text = onText;
    const int result = md_parse(utf8.constData(), MD_SIZE(utf8.size()), &parser, &builder);
    // md4c only fails when it runs out of memory; what it built so far is
    // still a valid document, so the reader shows that rather than nothing.
    if (result != 0)
        qWarning() << "md4c stopped parsing early with code" << result;
    return builder.takeBlocks();
}
