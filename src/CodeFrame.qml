import QtQuick
import QtQuick.Controls

// Verbatim text in a framed box that scrolls sideways on its own, so a long
// line never widens the page. Code, Mermaid source and raw HTML use it.
Rectangle {
    id: frame

    property ReaderStyle reader
    property string source
    // The source colored as rich text; until it arrives, the plain source.
    property string highlighted
    property string caption

    // A fence's text ends with its last line's newline; it isn't a line.
    readonly property string shownText: source.replace(/\n+$/, "")

    implicitHeight: scroller.y + scroller.height + reader.codePadding
    radius: theme.radius
    color: reader.codeBackground
    border.width: 1
    border.color: reader.border
    // Code reads left to right in every language.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    Label {
        id: captionLabel
        textFormat: Text.PlainText
        visible: frame.caption !== ""
        anchors.top: parent.top
        anchors.topMargin: Math.round(frame.reader.codePadding * 0.6)
        anchors.right: parent.right
        anchors.rightMargin: frame.reader.codePadding
        text: frame.caption
        font.pixelSize: frame.reader.smallSize
        font.family: frame.reader.monoFamily
        color: frame.reader.quoteText
    }

    Flickable {
        id: scroller
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: captionLabel.visible ? captionLabel.bottom : parent.top
        anchors.topMargin: captionLabel.visible ? 0 : frame.reader.codePadding
        anchors.leftMargin: frame.reader.codePadding
        anchors.rightMargin: frame.reader.codePadding
        height: code.contentHeight + (horizontalBar.visible ? horizontalBar.height : 0)
        contentWidth: code.implicitWidth
        contentHeight: height
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        ScrollBar.horizontal: ScrollBar {
            id: horizontalBar
            policy: scroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            visible: scroller.interactive
        }

        Text {
            id: code
            text: frame.highlighted !== "" ? frame.reader.matchStyle + frame.highlighted : frame.shownText
            textFormat: frame.highlighted !== "" ? Text.RichText : Text.PlainText
            font.family: frame.reader.monoFamily
            font.pixelSize: frame.reader.codeSize
            lineHeight: frame.reader.codeLineHeight
            // Shown as typed: ligatures would draw "->" as an arrow.
            font.features: { "liga": 0, "calt": 0 }
            color: frame.reader.text
        }
    }

    ScrollHint {
        flickable: scroller
        color: frame.reader.codeBackground
        fadeWidth: Math.round(frame.reader.bodySize * 2.5)
        bottomInset: horizontalBar.visible ? horizontalBar.height : 0
    }
}
