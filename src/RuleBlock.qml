import QtQuick

// A thematic break across the whole column, as GitHub draws it. Twice as
// thick as a heading's underline, so the two don't read as the same mark.
BlockRow {
    id: block

    readonly property int thickness: 2

    spacingAbove: reader.paragraphGap
    spacingBelow: reader.paragraphGap
    contentHeight: thickness

    Rectangle {
        width: parent.width
        height: block.thickness
        color: block.reader.border
    }
}
