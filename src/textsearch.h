#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "block.h"

// Finding text in a document and marking it in the rich text the view shows.
// Plain Qt Core, so it runs on a worker thread and tests need no window.
namespace TextSearch {

// One occurrence of the query: the block it is in, and which occurrence in
// that block's text it is, counted from 0.
struct Match {
    int row = -1;
    int occurrence = -1;

    bool operator==(const Match &other) const { return row == other.row && occurrence == other.occurrence; }
};

// The class names the marked text carries. The view's style sheet colors
// them, so the marks follow the theme without the model knowing any colors.
inline const QString matchClass = QStringLiteral("match");
inline const QString currentMatchClass = QStringLiteral("current");

// Every occurrence of the query in the text the reader sees, ignoring case,
// in document order. Occurrences don't overlap: "aa" in "aaaa" is two. A
// Mermaid block whose source is in drawnDiagrams shows a picture, not text.
QList<Match> findMatches(const BlockList &blocks, const QString &query, const QSet<QString> &drawnDiagrams = {});

// How often the query occurs in what the view shows of a block as text,
// where it can be marked: none in an image, whose description and title are
// not marked, and a table's cells one by one, so a query never counts across
// two cells.
int countShownMatches(const Block &block, const QString &query);

// A table's cells as the view lays them out: the header, then every row cut
// or filled to the header's width, so no cell shifts into another column.
QList<QStringList> tableGrid(const Block &block);

// How often the query occurs in this text, ignoring case.
int countMatches(const QString &text, const QString &query);

// The text a reader sees in a piece of the parser's or the highlighter's rich
// text: tags dropped, <br> as a line break and entities decoded. A query is
// matched against this, never against the markup.
QString visibleText(const QString &richText);

// The rich text with every occurrence of the query wrapped in a span of
// matchClass, and occurrence `current` (counted from `firstOccurrence`, the
// number of occurrences in earlier pieces of the same block) in a span of
// currentMatchClass. Only text between tags is touched, and an entity is
// kept whole, so the markup and its escaping survive any query. A match that
// crosses a tag is marked piece by piece.
QString markMatches(const QString &richText, const QString &query, int current = -1, int firstOccurrence = 0);

} // namespace TextSearch
