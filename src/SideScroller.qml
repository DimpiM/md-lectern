import QtQuick
import QtQuick.Controls

// Content wider than its place scrolls sideways on its own, so it never
// widens the page: a scroll bar while there is more to see, and the hidden
// edge fading out. Its height is the content's plus the bar's. The window's
// H and L keys and Shift with the mouse wheel reach it too, since not every
// mouse has a sideways wheel.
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

    // Half a view per step, so a step never skips anything unseen.
    function scrollSideways(direction) {
        const step = scroller.width * 0.5
        const last = Math.max(0, scroller.contentWidth - scroller.width)
        scroller.contentX = Math.max(0, Math.min(last, scroller.contentX + direction * step))
    }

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

        WheelHandler {
            acceptedModifiers: Qt.ShiftModifier
            enabled: scroller.interactive
            onWheel: event => {
                const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                side.scrollSideways(-delta / 120 * 0.25)
            }
        }
    }

    ScrollHint {
        flickable: scroller
        color: side.fadeColor
        fadeWidth: side.fadeWidth
        bottomInset: side.barHeight
    }
}
