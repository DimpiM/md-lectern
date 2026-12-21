import QtQuick
import QtQuick.Controls

// A Mermaid diagram. Until its picture is rendered (or when it can't be), the
// reader sees the diagram's source, so nothing is ever blank, and below it
// why there is no picture.
BlockRow {
    id: block

    required property string plainText
    required property url diagramUrl
    required property string diagramError
    // Only set while a search marks something in the source.
    required property string highlightedCode

    readonly property bool hasDiagram: diagram.status === Image.Ready

    contentHeight: hasDiagram ? diagramScroller.height : fallback.height

    // At its own size, so labels stay as large as the text around them; a
    // diagram wider than the column scrolls sideways, like code.
    Flickable {
        id: diagramScroller
        visible: block.hasDiagram
        width: parent.width
        height: diagram.height + (horizontalBar.visible ? horizontalBar.height : 0)
        contentWidth: diagram.width
        contentHeight: height
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        // Diagrams read left to right in every language.
        LayoutMirroring.enabled: false
        ScrollBar.horizontal: ScrollBar {
            id: horizontalBar
            policy: diagramScroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            visible: diagramScroller.interactive
        }

        Image {
            id: diagram
            x: Math.max(0, Math.round((diagramScroller.width - width) / 2))
            width: implicitWidth
            height: implicitHeight
            source: block.diagramUrl
            asynchronous: true
            fillMode: Image.PreserveAspectFit
        }
    }

    ScrollHint {
        visible: block.hasDiagram
        flickable: diagramScroller
        color: block.reader.background
        fadeWidth: Math.round(block.reader.bodySize * 2.5)
        bottomInset: horizontalBar.visible ? horizontalBar.height : 0
    }

    Column {
        id: fallback
        visible: !block.hasDiagram
        width: parent.width
        spacing: Math.round(block.reader.bodySize * 0.4)

        CodeFrame {
            width: parent.width
            reader: block.reader
            source: block.plainText
            highlighted: block.highlightedCode
            caption: qsTr("Mermaid diagram")
        }

        Label {
            objectName: "diagramError"
            textFormat: Text.PlainText
            visible: block.diagramError !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: block.diagramError
            // mmdc points at the error with a caret under the line, which
            // only lines up in a monospace font.
            font.family: block.reader.monoFamily
            font.pixelSize: block.reader.smallSize
            font.features: { "liga": 0, "calt": 0 }
            color: theme.colors.red
        }
    }
}
