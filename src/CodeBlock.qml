import QtQuick

BlockRow {
    id: block

    required property string plainText
    required property string codeLanguage
    required property string highlightedCode

    contentHeight: frame.implicitHeight

    CodeFrame {
        id: frame
        width: parent.width
        reader: block.reader
        source: block.plainText
        highlighted: block.highlightedCode
        caption: block.codeLanguage
    }
}
