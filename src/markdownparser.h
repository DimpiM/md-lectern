#pragma once

#include <QString>

#include "block.h"

// Turns a Markdown document into the flat block list of block.h, using md4c
// with GitHub's dialect: tables, ~~strikethrough~~, task lists and bare URLs,
// www. addresses and e-mail addresses as links. Footnotes and admonitions are
// off, because block.h has no block for them; they read as plain text.
//
// What lands where:
// - Lists and quotes become depths on the blocks inside them. A paragraph of
//   a list item goes into that ListItem block (a second paragraph is joined
//   with a blank line); text that follows a nested list in the same item
//   becomes a Paragraph with the item's listDepth. Any other block inside a
//   list (code, table, heading) keeps the listDepth of the list it sits in.
// - Images are never inline: each image becomes an Image block right after
//   the paragraph, heading, list item or table that contained it, and a
//   paragraph that held nothing but images is dropped.
// - Raw HTML is never interpreted. An HTML block becomes an Html block with
//   its source in plainText; inline HTML is shown as escaped text.
// - Code blocks keep their source in plainText and the fence's language in
//   codeLanguage; a "mermaid" fence becomes a Mermaid block instead.
//   Code, Mermaid, Html, Table, Image and Rule blocks leave richText empty.
// - Inline content is Qt rich text built from <b>, <i>, <s>, <code>,
//   <a href> and <br> only (see richtext.h), with all document text escaped.
//   Links whose target is not safe (see RichText::isSafeLinkTarget) are
//   written as their text alone.
//
// Pure and reentrant: safe to call from a worker thread.
BlockList parseMarkdown(const QString &text);
