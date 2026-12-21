import QtQuick

BlockRow {
    id: block

    required property string plainText
    required property string codeLanguage

    contentHeight: frame.implicitHeight

    CodeFrame {
        id: frame
        width: parent.width
        reader: block.reader
        source: block.plainText
        caption: block.codeLanguage
    }
}
