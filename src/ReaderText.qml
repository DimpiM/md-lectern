import QtQuick

// Rich text as the parser built it, with the theme's style sheet, wrapping in
// the width it is given. Links go to the backend, which decides what opens.
// Size rows by `textHeight`: with rich text and a line height, implicitHeight
// leaves out the last line's extra space, so the next block would overlap.
Text {
    id: label

    property ReaderStyle reader
    property string richText
    readonly property real textHeight: contentHeight

    text: reader.richTextStyle + richText
    textFormat: Text.RichText
    wrapMode: Text.Wrap
    font.pixelSize: reader.bodySize
    lineHeight: reader.lineHeight
    color: reader.text
    linkColor: reader.link
    onLinkActivated: link => backend.openLink(link)

    HoverHandler {
        cursorShape: label.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}
