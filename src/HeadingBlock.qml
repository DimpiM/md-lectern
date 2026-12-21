import QtQuick

BlockRow {
    id: block

    required property string richText
    required property int headingLevel

    readonly property bool underlined: headingLevel <= 2
    spacingAbove: Math.round(reader.bodySize * (headingLevel <= 2 ? 1.5 : 1.0))
    spacingBelow: Math.round(reader.bodySize * (underlined ? 0.75 : 0.45))
    contentHeight: label.textHeight + (underlined ? rule.anchors.topMargin + rule.height : 0)

    ReaderText {
        id: label
        width: parent.width
        reader: block.reader
        richText: block.richText
        font.pixelSize: block.reader.headingSize(block.headingLevel)
        font.weight: block.headingLevel <= 3 ? Font.Bold : Font.DemiBold
        font.letterSpacing: block.headingLevel === 1 ? -0.5 : 0
        lineHeight: block.reader.headingLineHeight
        color: block.headingLevel === 6 ? block.reader.quoteText : block.textColor
    }

    Rectangle {
        id: rule
        visible: block.underlined
        anchors.top: label.bottom
        anchors.topMargin: Math.round(block.reader.bodySize * 0.35)
        width: parent.width
        height: 1
        color: block.reader.border
    }
}
