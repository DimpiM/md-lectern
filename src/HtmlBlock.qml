import QtQuick

// Raw HTML from the document, shown as its text and never rendered.
BlockRow {
    id: block

    required property string plainText
    // Only set while a search marks something in it.
    required property string highlightedCode

    contentHeight: frame.implicitHeight

    CodeFrame {
        id: frame
        width: parent.width
        reader: block.reader
        source: block.plainText
        highlighted: block.highlightedCode
        caption: qsTr("HTML, shown as text")
    }
}
