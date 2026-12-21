#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// The contract between the parser, the block model and the view. The parser
// turns a Markdown document into a flat list of these, so the view can show
// every block as one virtualized list row, and resizing only re-wraps text.
// Plain Qt Core on purpose: the parser and its tests never need a window.

enum class BlockType {
    Heading,
    Paragraph,
    ListItem,
    Code,
    Mermaid,
    Table,
    Image,
    Rule,
    // Raw HTML from the file. Shown as text and never rendered, so a document
    // cannot run scripts or load remote content behind the reader's back.
    Html,
};

enum class TaskState {
    None,
    Open,
    Done,
};

enum class ColumnAlignment {
    Default,
    Left,
    Center,
    Right,
};

struct Block {
    BlockType type = BlockType::Paragraph;

    // Inline content as Qt rich text, built once while parsing with every bit
    // of document text escaped, so the view can hand it to a Text item as is.
    QString richText;

    // The block's text without markup: what search matches against, and the
    // source of Code, Mermaid and Html blocks, which the view shows verbatim.
    QString plainText;

    // Heading
    int headingLevel = 0;
    // GitHub-style slug, so "#anchor" links written for GitHub land here too.
    QString anchor;

    // ListItem: nesting is flattened into a depth so a long list stays
    // virtualizable instead of becoming one huge row. Depth 1 is top level.
    int listDepth = 0;
    bool listOrdered = false;
    int listNumber = 0;
    // The first item of its list: a list that follows another one at the
    // same depth is a list of its own and is set apart like a paragraph.
    bool listStart = false;
    TaskState taskState = TaskState::None;

    // Any block can sit inside quotes, so quotes are a depth on every block
    // rather than a block type of their own. 0 means not quoted.
    int quoteDepth = 0;

    // Code: the fence's info string, empty when none was given.
    QString codeLanguage;

    // Table: cells as rich text, like richText above.
    QStringList tableHeader;
    QList<QStringList> tableRows;
    QList<ColumnAlignment> tableAlignments;

    // Image: the source exactly as written in the Markdown. Resolving it
    // against the document's folder, or deciding it is remote, is the view
    // model's job, because only it knows where the document lives.
    QString imageSource;
    QString imageAlt;
    QString imageTitle;
};

using BlockList = QList<Block>;
