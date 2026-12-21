import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// An image on its own line. Local images load in the background, never
// larger than they are nor than the column's widest size; web images wait
// for the reader's click, unless they were fetched before.
BlockRow {
    id: block

    required property url imageUrl
    required property bool imageRemote
    required property string imageHost
    required property bool imageLoading
    required property string imageError
    required property size imageSize
    required property string imageSource
    required property string imageAlt
    required property string imageTitle

    // The backend reads a local image's size before the view shows it, so
    // the row has its final height from the start and nothing below jumps.
    readonly property bool sizeKnown: imageSize.width > 0 && imageSize.height > 0
    readonly property bool showsPicture: imageUrl.toString() !== "" && sizeKnown && picture.status !== Image.Error
    // A web image nobody has fetched yet, and that isn't on its way.
    readonly property bool waitsForClick: imageRemote && imageUrl.toString() === "" && !imageLoading
    readonly property real decodeWidth: Math.round(reader.maxColumnWidth * Screen.devicePixelRatio)

    contentHeight: imageColumn.height

    Column {
        id: imageColumn
        width: parent.width
        spacing: Math.round(block.reader.bodySize * 0.4)

        Item {
            visible: block.showsPicture
            anchors.horizontalCenter: parent.horizontalCenter
            width: block.sizeKnown ? Math.min(block.imageSize.width, parent.width) : 0
            height: block.sizeKnown ? Math.round(width * block.imageSize.height / block.imageSize.width) : 0

            Image {
                id: picture
                anchors.fill: parent
                source: block.sizeKnown ? block.imageUrl : ""
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                mipmap: true
                // Bound to the widest the column gets, not its current width,
                // so resizing the window never decodes the image again.
                sourceSize.width: block.sizeKnown ? Math.min(block.imageSize.width, block.decodeWidth) : block.decodeWidth
            }

            Rectangle {
                anchors.fill: parent
                visible: picture.status !== Image.Ready
                radius: theme.radius
                color: block.reader.codeBackground
            }
        }

        // A web image not yet asked for or on its way, or one that can't be
        // shown: a quiet box with the image's description and why.
        Rectangle {
            visible: !block.showsPicture
            width: parent.width
            height: placeholder.implicitHeight + 2 * block.reader.codePadding
            radius: theme.radius
            color: block.reader.codeBackground
            border.width: 1
            border.color: block.reader.border

            Column {
                id: placeholder
                anchors.centerIn: parent
                width: parent.width - 2 * block.reader.codePadding
                spacing: Math.round(block.reader.bodySize * 0.5)

                Label {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: block.imageAlt !== "" ? block.imageAlt : block.imageSource
                    font.pixelSize: block.reader.bodySize
                    color: block.textColor
                }
                Label {
                    objectName: "imageStatus"
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: block.imageError !== "" ? block.imageError
                        : block.imageLoading ? qsTr("Loading the image from %1 …").arg(block.imageHost)
                        : block.waitsForClick ? qsTr("Image from %1").arg(block.imageHost)
                        : qsTr("The image could not be loaded.")
                    font.pixelSize: block.reader.smallSize
                    color: block.imageError !== "" ? theme.colors.red : block.reader.quoteText
                }
                Button {
                    objectName: "loadImageButton"
                    visible: block.waitsForClick
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: block.imageError !== "" ? qsTr("Try again") : qsTr("Load image")
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: backend.requestRemoteImage(block.imageSource)
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            visible: block.imageTitle !== ""
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: block.imageTitle
            font.pixelSize: block.reader.smallSize
            font.italic: true
            color: block.reader.quoteText
        }
    }
}
