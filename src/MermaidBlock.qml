import QtQuick

// A Mermaid diagram. Until its picture is rendered (or when it can't be), the
// reader sees the diagram's source, so nothing is ever blank.
BlockRow {
    id: block

    required property string plainText

    // The rendered diagram, once there is one.
    property url diagramSource: ""
    readonly property bool hasDiagram: diagram.status === Image.Ready

    contentHeight: hasDiagram ? diagram.height : frame.implicitHeight

    Image {
        id: diagram
        visible: block.hasDiagram
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(implicitWidth, parent.width)
        height: implicitWidth > 0 ? Math.round(width * implicitHeight / implicitWidth) : 0
        source: block.diagramSource
        asynchronous: true
        fillMode: Image.PreserveAspectFit
    }

    CodeFrame {
        id: frame
        visible: !block.hasDiagram
        width: parent.width
        reader: block.reader
        source: block.plainText
        caption: qsTr("Mermaid diagram")
    }
}
