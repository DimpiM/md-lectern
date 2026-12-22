import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A table in a framed grid: a header row, striped body rows, each column
// aligned as the Markdown says. A table wider than the column scrolls
// sideways on its own.
BlockRow {
    id: block

    required property var tableHeader
    required property var tableCells
    required property var tableAlignments

    contentHeight: frame.height

    Rectangle {
        id: frame
        objectName: "tableFrame"
        width: Math.min(parent.width, grid.width + 2 * border.width)
        height: scroller.implicitHeight + 2 * border.width
        radius: Math.min(4, theme.radius)
        color: "transparent"
        border.width: 1
        border.color: block.reader.border
        clip: true

        SideScroller {
            id: scroller
            anchors.fill: parent
            anchors.margins: frame.border.width
            contentWidth: grid.width
            contentHeight: grid.implicitHeight
            fadeColor: block.reader.background
            fadeWidth: Math.round(block.reader.bodySize * 2.5)

            // Fits the table into the column: long cells give way, down to
            // their smallest width, and only then does the table stand out
            // and scroll.
            RowLayout {
                width: frame.parent.width - 2 * frame.border.width

                GridLayout {
                    id: grid
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth
                    columns: Math.max(1, block.tableHeader.length)
                    rowSpacing: 0
                    columnSpacing: 0

                    Repeater {
                        model: block.tableCells
                        delegate: Label {
                            id: cell
                            required property var modelData
                            readonly property bool header: modelData.row < 0

                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            // Layouts let an item shrink only as far as told.
                            Layout.minimumWidth: Math.min(implicitWidth, block.reader.bodySize * 22)
                            topPadding: Math.round(block.reader.bodySize * 0.45)
                            bottomPadding: topPadding
                            leftPadding: Math.round(block.reader.bodySize * 0.8)
                            rightPadding: leftPadding
                            text: block.reader.richTextStyle + modelData.text
                            textFormat: Text.RichText
                            wrapMode: Text.Wrap
                            font.pixelSize: Math.round(block.reader.bodySize * 0.94)
                            font.bold: header
                            font.features: { "tnum": 1 }
                            color: block.textColor
                            linkColor: block.reader.link
                            horizontalAlignment: block.tableAlignments[modelData.column] || Text.AlignLeft
                            onLinkActivated: link => backend.openLink(link)

                            background: Rectangle {
                                color: cell.header ? block.reader.tableHeader
                                     : cell.modelData.row % 2 === 1 ? block.reader.zebra : "transparent"

                                Rectangle {
                                    visible: cell.header
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: block.reader.border
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
