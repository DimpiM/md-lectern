import QtQuick

// One bar per quote level, the full height of the row, so the bars of
// consecutive quoted blocks join into one line.
Row {
    id: bars

    property int depth: 0
    property ReaderStyle reader

    readonly property int barWidth: 3
    spacing: reader.quoteIndent - barWidth

    Repeater {
        model: bars.depth
        delegate: Rectangle {
            width: bars.barWidth
            height: bars.height
            radius: 1
            color: bars.reader.quoteBar
        }
    }
}
