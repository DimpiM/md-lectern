#pragma once

#include <QList>
#include <QString>

#include "block.h"

// The document's headings, as the table of contents lists them. Plain Qt
// Core, so tests need no window.
namespace Outline {

struct Entry {
    QString title;
    // How far the entry is indented: 0 for the document's highest heading
    // level, so a file that starts at "##" doesn't indent everything.
    int depth = 0;
    // The heading's row in the block list.
    int row = -1;
    // The heading's own direction, not the interface language's, as the
    // page shows it.
    bool rightToLeft = false;

    bool operator==(const Entry &other) const {
        return title == other.title && depth == other.depth && row == other.row && rightToLeft == other.rightToLeft;
    }
};

QList<Entry> build(const BlockList &blocks);

// The entry whose section the given block row belongs to: the last heading
// at or before it, or -1 when the row comes before the first heading.
int entryForRow(const QList<Entry> &entries, int row);

} // namespace Outline
