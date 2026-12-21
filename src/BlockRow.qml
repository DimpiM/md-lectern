import QtQuick

// What every block shares: one full-width list row with the reading column
// centered in it, the quote bars at its start, and the gaps around it. A
// block puts its content inside and says how tall it is.
Item {
    id: row

    required property int index
    required property int quoteDepth
    required property bool rightToLeft
    required property string nextKind
    required property int nextQuoteDepth
    property ReaderStyle reader

    property real spacingAbove: 0
    property real spacingBelow: reader.paragraphGap
    property real contentHeight: 0
    readonly property color textColor: quoteDepth > 0 ? reader.quoteText : reader.text
    default property alias content: body.data

    width: ListView.view ? ListView.view.width : 0
    // Called by the window's H and L keys for the rows in view: whatever
    // shown in the row scrolls sideways (code, a table, a diagram) moves.
    function scrollSideways(direction) {
        scrollSidewaysWithin(body, direction)
    }
    function scrollSidewaysWithin(item, direction) {
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (!child.visible)
                continue
            if (typeof child.scrollSideways === "function")
                child.scrollSideways(direction)
            else
                scrollSidewaysWithin(child, direction)
        }
    }

    // Whole pixels, or the quote bars of neighbouring rows show seams.
    height: Math.ceil((index > 0 ? spacingAbove : 0) + contentHeight + spacingBelow)

    // The document's own direction, not the interface language's: a German
    // text stays left to right in an Arabic desktop, a Hebrew one flips.
    LayoutMirroring.enabled: rightToLeft
    LayoutMirroring.childrenInherit: true

    Item {
        id: column
        anchors.horizontalCenter: parent.horizontalCenter
        width: row.reader.columnWidth
        height: parent.height

        QuoteBar {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            depth: row.quoteDepth
            nextDepth: row.nextQuoteDepth
            textBottom: body.y + body.height
            reader: row.reader
        }

        Item {
            id: body
            anchors.left: parent.left
            anchors.leftMargin: row.quoteDepth * row.reader.quoteIndent
            anchors.right: parent.right
            y: row.index > 0 ? row.spacingAbove : 0
            height: row.contentHeight
        }
    }
}
