import QtQuick
import QtQuick.Controls

// The table of contents: the document's headings, indented by level, with
// the one the reader is in marked. A click or Enter on an entry asks the
// window to jump there. The keyboard moves a selection of its own while the
// pane has the keyboard, so reading position and selection never fight.
Rectangle {
    id: pane

    property ReaderStyle reader
    property var outline
    // Whether the arrow keys move the selection here rather than the page.
    property bool keyboardActive: false
    property int selectedIndex: -1
    // The selection rides along with the reader's place until the reader
    // moves it, so Enter goes where the highlight in the pane says.
    property bool selectionFollowsReader: true

    signal entryChosen(int row)

    color: Qt.tint(reader.background, Qt.alpha(reader.text, 0.035))

    function selectCurrent() {
        selectedIndex = Math.max(0, outline.currentIndex)
        selectionFollowsReader = true
        entries.positionViewAtIndex(selectedIndex, ListView.Contain)
    }

    function moveSelection(step) {
        if (entries.count === 0)
            return
        selectedIndex = Math.max(0, Math.min(entries.count - 1, selectedIndex + step))
        selectionFollowsReader = false
        entries.positionViewAtIndex(selectedIndex, ListView.Contain)
    }

    function chooseSelected() {
        if (selectedIndex >= 0 && selectedIndex < entries.count)
            pane.entryChosen(pane.outline.rowOf(selectedIndex))
    }

    // The line between the pane and the page, on the page's side.
    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: pane.reader.border
    }

    Label {
        id: heading
        textFormat: Text.PlainText
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Math.round(pane.reader.bodySize * 1.1)
        text: qsTr("Contents")
        font.pixelSize: pane.reader.smallSize
        font.bold: true
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
        color: pane.reader.quoteText
        elide: Text.ElideRight
    }

    ListView {
        id: entries
        objectName: "outlineEntries"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: heading.bottom
        anchors.bottom: parent.bottom
        anchors.topMargin: Math.round(pane.reader.bodySize * 0.6)
        clip: true
        model: pane.outline
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        bottomMargin: pane.reader.bodySize
        ScrollBar.vertical: ScrollBar { }

        // The reader's heading stays in sight as the page scrolls.
        Connections {
            target: pane.outline
            function onCurrentIndexChanged() {
                if (pane.outline.currentIndex < 0)
                    return
                if (!pane.keyboardActive)
                    entries.positionViewAtIndex(pane.outline.currentIndex, ListView.Contain)
                else if (pane.selectionFollowsReader)
                    pane.selectCurrent()
            }
        }

        delegate: Rectangle {
            id: entry

            required property int index
            required property string title
            required property int depth
            required property int row
            required property bool rightToLeft

            readonly property bool current: index === pane.outline.currentIndex
            readonly property bool selected: pane.keyboardActive && index === pane.selectedIndex

            // Indented from where the heading's own text starts.
            LayoutMirroring.enabled: rightToLeft
            LayoutMirroring.childrenInherit: true
            width: ListView.view.width
            height: label.implicitHeight + Math.round(pane.reader.bodySize * 0.6)
            color: selected ? pane.reader.selection
                 : hover.hovered ? Qt.tint(pane.color, Qt.alpha(pane.reader.text, 0.05))
                 : "transparent"

            // The reader's place: a bar in the accent at the entry's start.
            Rectangle {
                visible: entry.current
                anchors.left: parent.left
                width: 3
                height: parent.height
                color: pane.reader.accent
            }

            Label {
                id: label
                textFormat: Text.PlainText
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: Math.round(pane.reader.bodySize * (1.1 + 0.9 * Math.min(entry.depth, 5)))
                anchors.rightMargin: Math.round(pane.reader.bodySize * 0.8)
                text: entry.title
                elide: Text.ElideRight
                font.pixelSize: entry.depth === 0 ? pane.reader.bodySize : pane.reader.smallSize
                font.bold: entry.current || entry.depth === 0
                color: entry.current ? pane.reader.accent
                     : entry.depth === 0 ? pane.reader.text : pane.reader.quoteText
            }

            HoverHandler {
                id: hover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: pane.entryChosen(entry.row)
            }
        }
    }

    // A document without headings gets a word, never a blank pane.
    Label {
        objectName: "outlineEmpty"
        textFormat: Text.PlainText
        visible: entries.count === 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: heading.bottom
        anchors.margins: Math.round(pane.reader.bodySize * 1.1)
        text: qsTr("This document has no headings.")
        wrapMode: Text.Wrap
        font.pixelSize: pane.reader.smallSize
        color: pane.reader.quoteText
    }
}
