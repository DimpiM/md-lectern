import QtQuick

BlockRow {
    id: block

    required property string richText

    contentHeight: label.textHeight

    ReaderText {
        id: label
        width: parent.width
        reader: block.reader
        richText: block.richText
        color: block.textColor
    }
}
