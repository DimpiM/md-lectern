#include "outline.h"

#include <algorithm>

namespace Outline {

QList<Entry> build(const BlockList &blocks) {
    int highestLevel = 0;
    for (const Block &block : blocks)
        if (block.type == BlockType::Heading && (highestLevel == 0 || block.headingLevel < highestLevel))
            highestLevel = block.headingLevel;

    QList<Entry> entries;
    for (qsizetype row = 0; row < blocks.size(); ++row) {
        const Block &block = blocks[row];
        if (block.type != BlockType::Heading)
            continue;
        // A hard line break inside a heading would make a two-line entry.
        const QString title = block.plainText.simplified();
        // A heading with no text has nothing to show or click.
        if (title.isEmpty())
            continue;
        entries.append({title, block.headingLevel - highestLevel, int(row), title.isRightToLeft()});
    }
    return entries;
}

int entryForRow(const QList<Entry> &entries, int row) {
    const auto after = std::upper_bound(entries.cbegin(), entries.cend(), row,
                                        [](int value, const Entry &entry) { return value < entry.row; });
    return int(after - entries.cbegin()) - 1;
}

} // namespace Outline
