import QtQuick
import QtQuick.Controls

// Content wider than its place scrolls sideways on its own, so it never
// widens the page: a scroll bar while there is more to see, and the hidden
// edge fading out. Its height is the content's plus the bar's.
Item {
    id: side

    default property alias content: scroller.flickableData
    property real contentWidth
    property real contentHeight
    // The background the hidden edge fades into.
    property color fadeColor
    property real fadeWidth: 32
    readonly property real barHeight: horizontalBar.visible ? horizontalBar.height : 0

    implicitHeight: contentHeight + barHeight

    Flickable {
        id: scroller
        anchors.fill: parent
        contentWidth: side.contentWidth
        contentHeight: side.contentHeight
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        ScrollBar.horizontal: ScrollBar {
            id: horizontalBar
            policy: scroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            visible: scroller.interactive
        }
    }

    ScrollHint {
        flickable: scroller
        color: side.fadeColor
        fadeWidth: side.fadeWidth
        bottomInset: side.barHeight
    }
}
