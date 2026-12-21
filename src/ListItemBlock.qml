import QtQuick

// One item of a list, however deeply nested: the depth indents it, so a long
// list stays one row per item.
BlockRow {
    id: block

    required property string richText
    required property int listDepth
    required property bool listOrdered
    required property int listNumber
    required property string taskState

    readonly property var bullets: ["•", "◦", "▪"]
    readonly property bool task: taskState !== ""
    readonly property bool done: taskState === "done"

    spacingBelow: nextKind === "listItem" ? reader.itemGap : reader.paragraphGap
    contentHeight: Math.max(label.textHeight, marker.height)

    Item {
        id: marker
        anchors.left: parent.left
        anchors.leftMargin: Math.max(0, block.listDepth - 1) * block.reader.listIndent
        width: block.reader.listIndent
        // The first line's glyphs: rich text puts a line's extra height below them.
        height: block.reader.bodyMetrics.height

        // Same font and line height as the item's text, so they share a baseline.
        Text {
            textFormat: Text.PlainText
            visible: !block.task
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.rightMargin: Math.round(block.reader.bodySize * 0.5)
            horizontalAlignment: block.listOrdered ? Text.AlignRight : Text.AlignHCenter
            text: block.listOrdered ? block.listNumber + "." : block.bullets[(block.listDepth - 1) % block.bullets.length]
            font.pixelSize: block.reader.bodySize
            font.features: { "tnum": 1 }
            lineHeight: block.reader.lineHeight
            color: block.listOrdered ? block.reader.quoteText : block.reader.accent
        }

        // A task's box: drawn rather than a CheckBox, since a reader can't
        // tick it and a control would invite the click.
        Rectangle {
            visible: block.task
            anchors.verticalCenter: parent.verticalCenter
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.round(block.reader.bodySize * 0.95)
            height: width
            radius: Math.min(4, theme.radius)
            color: block.done ? block.reader.accent : "transparent"
            border.width: block.done ? 0 : 2
            border.color: block.reader.quoteText

            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                visible: block.done
                text: "✓"
                font.pixelSize: Math.round(parent.height * 0.8)
                font.bold: true
                color: theme.accentForeground
            }
        }
    }

    ReaderText {
        id: label
        anchors.left: marker.right
        anchors.right: parent.right
        reader: block.reader
        richText: block.richText
        color: block.done ? block.reader.quoteText : block.textColor
    }
}
