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
        width: Math.min(parent.width, grid.implicitWidth + 2 * border.width)
        height: grid.implicitHeight + 2 * border.width + (horizontalBar.visible ? horizontalBar.height : 0)
        radius: Math.min(4, theme.radius)
        color: "transparent"
        border.width: 1
        border.color: block.reader.border
        clip: true

        Flickable {
            id: scroller
            anchors.fill: parent
            anchors.margins: frame.border.width
            contentWidth: grid.implicitWidth
            contentHeight: grid.implicitHeight
            clip: true
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentWidth > width
            ScrollBar.horizontal: ScrollBar {
                id: horizontalBar
                policy: scroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                visible: scroller.interactive
            }

            GridLayout {
                id: grid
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
                        // Wide cells wrap rather than make one column take the page.
                        Layout.maximumWidth: block.reader.bodySize * 22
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

        ScrollHint {
            flickable: scroller
            color: block.reader.background
            fadeWidth: Math.round(block.reader.bodySize * 2.5)
            bottomInset: horizontalBar.visible ? horizontalBar.height : 0
        }
    }
}
