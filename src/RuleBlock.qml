import QtQuick

BlockRow {
    id: block

    spacingAbove: reader.paragraphGap
    spacingBelow: reader.paragraphGap * 2
    contentHeight: 1

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.round(parent.width * 0.4)
        height: 1
        color: block.reader.border
    }
}
