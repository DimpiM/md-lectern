import QtQuick

// Raw HTML from the document, shown as its text and never rendered.
BlockRow {
    id: block

    required property string plainText

    contentHeight: frame.implicitHeight

    CodeFrame {
        id: frame
        width: parent.width
        reader: block.reader
        source: block.plainText
        caption: qsTr("HTML, shown as text")
    }
}
