import QtQuick

// One bar per quote level. A level the next row stays in runs the full height
// of the row, so the bars of consecutive quoted blocks join into one line; a
// level that ends here stops with the text, not with the gap below it.
Row {
    id: bars

    property int depth: 0
    property int nextDepth: 0
    property real textBottom: height
    property ReaderStyle reader

    readonly property int barWidth: 3
    spacing: reader.quoteIndent - barWidth

    Repeater {
        model: bars.depth
        // Square ends: rounded ones leave a notch where two rows meet.
        delegate: Rectangle {
            required property int index
            width: bars.barWidth
            height: index < bars.nextDepth ? bars.height : Math.ceil(bars.textBottom)
            color: bars.reader.quoteBar
        }
    }
}
