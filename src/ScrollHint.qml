import QtQuick

// Shows at once that a block scrolls sideways: the edge where more content
// is hidden fades into the block's background. Lay it over the Flickable.
Item {
    id: hint

    property Flickable flickable
    property color color
    property real fadeWidth: 32
    // Keeps the fade off a scroll bar along the bottom.
    property real bottomInset: 0

    readonly property real hiddenBefore: flickable ? flickable.contentX : 0
    readonly property real hiddenAfter: flickable ? flickable.contentWidth - flickable.width - flickable.contentX : 0

    x: flickable ? flickable.x : 0
    y: flickable ? flickable.y : 0
    width: flickable ? flickable.width : 0
    height: flickable ? flickable.height - bottomInset : 0

    Rectangle {
        objectName: "fadeBefore"
        visible: hint.hiddenBefore > 1
        anchors.left: parent.left
        width: hint.fadeWidth
        height: parent.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: hint.color }
            GradientStop { position: 1; color: Qt.alpha(hint.color, 0) }
        }
    }

    Rectangle {
        objectName: "fadeAfter"
        visible: hint.hiddenAfter > 1
        anchors.right: parent.right
        width: hint.fadeWidth
        height: parent.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.alpha(hint.color, 0) }
            GradientStop { position: 1; color: hint.color }
        }
    }
}
