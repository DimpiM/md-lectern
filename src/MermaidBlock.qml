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
    // A wide diagram shrinks to the column, but only while its labels stay
    // readable; below that it keeps this scale and scrolls sideways.
    readonly property real minimumScale: 0.6
    readonly property real diagramScale: diagram.implicitWidth > 0
        ? Math.max(minimumScale, Math.min(1, diagramScroller.width / diagram.implicitWidth)) : 1

    contentHeight: hasDiagram ? diagramScroller.height : fallback.height

    // The diagrams in view are drawn first: on being made or reused, and when
    // the backend asks for every diagram again, after a theme switch.
    function announce() {
        backend.showingDiagram(block.plainText)
    }
    Component.onCompleted: announce()
    ListView.onReused: announce()
    Connections {
        target: backend
        function onDiagramsRequested() { block.announce() }
    }

    // At its own size, or smaller to fit the column, so labels stay about as
    // large as the text around them; one that would get too small scrolls
    // sideways, like code.
    SideScroller {
        id: diagramScroller
        visible: block.hasDiagram
        width: parent.width
        height: implicitHeight
        contentWidth: diagram.width
        contentHeight: diagram.height
        fadeColor: block.reader.background
        fadeWidth: Math.round(block.reader.bodySize * 2.5)
        // Diagrams read left to right in every language.
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true

        Image {
            id: diagram
            x: Math.max(0, Math.round((diagramScroller.width - width) / 2))
            width: Math.round(implicitWidth * block.diagramScale)
            height: Math.round(implicitHeight * block.diagramScale)
            source: block.diagramUrl
            asynchronous: true
            fillMode: Image.PreserveAspectFit
            // Shrunk without drawing it again, so a resize never renders the
            // SVG anew; mipmaps keep the thin lines and labels from flickering.
            mipmap: true
        }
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
            // Until the picture is in, the reader learns that it is coming.
            caption: block.diagramError !== "" ? qsTr("Mermaid diagram") : qsTr("Drawing the diagram …")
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
