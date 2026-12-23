import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQml.Models

ApplicationWindow {
    id: win
    width: 980
    height: 780
    minimumWidth: 420
    minimumHeight: 320
    visible: true
    title: backend.title !== "" ? qsTr("%1 – MD Lectern").arg(backend.title) : "MD Lectern"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool hasBlocks: blocks.count > 0
    // The space beside the column never drops below this, so text doesn't
    // touch the window's edge in a narrow window.
    readonly property int smallestSideMargin: Math.round(page.bodySize * 1.6)
    // The column takes the page's width, less margins that grow with it.
    readonly property real sideMarginShare: 0.06
    readonly property int sideMargin: Math.max(smallestSideMargin, Math.round(blocks.width * sideMarginShare))
    readonly property real availableColumnWidth: Math.max(120, blocks.width - 2 * sideMargin)
    onAvailableColumnWidthChanged: rewrap()

    // The table of contents sits beside the page when the window has room
    // for both, and over the page otherwise, rather than squeezing the text.
    readonly property int outlineWidth: Math.max(220, Math.min(360, Math.round(page.bodySize * 15)))
    readonly property bool outlineDocked: width - outlineWidth >= page.comfortableColumnWidth + 2 * smallestSideMargin
    // Which panels are open and which has the keys is decided in C++.
    readonly property var panels: backend.panels
    readonly property bool outlineShown: panels.outlineShown
    readonly property bool outlineKeys: panels.outlineKeys
    readonly property bool searchOpen: panels.searchOpen
    // Single-key shortcuts are off while the search field has the keyboard,
    // or typing an N would jump to the next match.
    readonly property bool typing: searchBar.typing

    // The block the reader is in: the one a little below the top of the
    // page, so a heading counts once it has scrolled into the upper part.
    readonly property int topRow: {
        const readingLine = blocks.contentY + Math.min(blocks.height * 0.25, page.bodySize * 6)
        const row = blocks.indexAt(blocks.width / 2, readingLine)
        if (row >= 0)
            return row
        return blocks.contentY <= blocks.originY ? 0 : Math.max(0, blocks.count - 1)
    }

    ReaderStyle {
        id: page
        baseSize: textSize.baseSize
        zoom: backend.zoom
        pixelRatio: Screen.devicePixelRatio
        background: theme.background
        text: theme.foreground
        accent: theme.accent
        muted: theme.colors.muted
        selection: theme.colors.selection
        border: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.16))
        currentMatchText: theme.accentForeground
    }

    PageScroller {
        id: scroller
        objectName: "scroller"
        view: blocks
        lineHeight: page.bodyLineHeight
        onReaderScrolled: win.letGo()
    }

    // Whatever keeps the page in place ends once the reader moves it.
    function letGo() {
        holdingEnd.stop()
        holdingRow.stop()
        holdingPlace.stop()
    }

    function jumpTo(end) {
        scroller.stop()
        win.letGo()
        // Positioning makes the rows at that end, so the list knows their
        // true heights, but it stops short of the list's margins.
        if (end) {
            blocks.positionViewAtEnd()
            stickToEnd()
            holdingEnd.restart()
        } else {
            blocks.positionViewAtBeginning()
            blocks.contentY = scroller.firstContentY()
        }
    }

    // Brings a block into sight: a heading at the top, a match anywhere.
    function showRow(row, mode) {
        scroller.stop()
        win.letGo()
        win.heldRow = row
        win.heldMode = mode
        blocks.positionViewAtIndex(row, mode)
        holdingRow.restart()
    }

    // Rows above the target learn their real height only once they are
    // made or their pictures load, which pushes the target away; put it
    // back until the rows have settled or the reader scrolls.
    property int heldRow: -1
    property int heldMode: ListView.Beginning
    function holdRow() {
        if (holdingRow.running && win.heldRow >= 0 && win.heldRow < blocks.count)
            blocks.positionViewAtIndex(win.heldRow, win.heldMode)
    }

    // The text at the top of the page: its row, and how far into the row as
    // a share of its height. Row -1 is the margin above the first row, whose
    // height doesn't change, so there the distance itself counts.
    function currentPlace() {
        const row = blocks.indexAt(blocks.width / 2, blocks.contentY)
        const item = row >= 0 ? blocks.itemAtIndex(row) : null
        return item ? { row: row, share: (blocks.contentY - item.y) / item.height, distance: 0 }
                    : { row: -1, share: 0, distance: blocks.contentY - blocks.originY }
    }

    // A new width gives every row a new height, which would carry the text
    // away from the reader. The place is taken before the rows re-wrap and
    // kept through a whole drag, or its rounding would add up.
    property var heldPlace: ({ row: -1, share: 0, distance: 0 })
    property real heldContentY: 0
    function rewrap() {
        const alreadyHeld = holdingPlace.running && blocks.contentY === win.heldContentY
        if (!alreadyHeld)
            win.heldPlace = win.currentPlace()
        page.columnWidth = win.availableColumnWidth
        if (!win.hasBlocks || holdingEnd.running || holdingRow.running)
            return
        blocks.forceLayout()
        win.putBackPlace()
        holdingPlace.restart()
    }

    function putBackPlace() {
        const top = scroller.firstContentY()
        const item = win.heldPlace.row >= 0 ? blocks.itemAtIndex(win.heldPlace.row) : null
        const place = item ? Math.round(item.y + win.heldPlace.share * item.height)
                           : blocks.originY + win.heldPlace.distance
        blocks.contentY = Math.max(top, Math.min(scroller.lastContentY(), place))
        win.heldContentY = blocks.contentY
    }

    // The page moved by any other hand is no longer held.
    function holdPlace() {
        if (holdingPlace.running && blocks.contentY === win.heldContentY)
            putBackPlace()
    }

    // The rows settle over a few frames; keep to whatever was asked for.
    function holdOn() {
        if (holdingEnd.running)
            win.stickToEnd()
        if (holdingRow.running)
            Qt.callLater(win.holdRow)
        if (holdingPlace.running)
            Qt.callLater(win.holdPlace)
    }

    // A match stays put when its block is in full view below the search
    // bar, and comes to the middle of the page otherwise.
    function revealRow(row) {
        scroller.stop()
        const item = blocks.itemAtIndex(row)
        const top = blocks.contentY + (win.searchOpen ? searchBar.y + searchBar.height : 0)
        if (item && item.y >= top && item.y + item.height <= blocks.contentY + blocks.height)
            return
        win.showRow(row, ListView.Center)
    }

    function chooseOutlineEntry(row) {
        win.showRow(row, ListView.Beginning)
        win.panels.leaveOutline()
    }

    // H and L move the wide code, tables and diagrams in view sideways,
    // which the keyboard could not reach otherwise.
    function scrollSideways(direction) {
        const rows = blocks.contentItem.children
        for (let i = 0; i < rows.length; ++i) {
            const row = rows[i]
            const inView = row.visible && row.y + row.height > blocks.contentY && row.y < blocks.contentY + blocks.height
            if (inView && typeof row.scrollSideways === "function")
                row.scrollSideways(direction)
        }
    }

    function stickToEnd() {
        blocks.contentY = scroller.lastContentY()
    }

    // How long rows may take to learn their true heights.
    readonly property int settleMs: 400

    // Rows made at the end only learn their wrapped height a moment later,
    // which pushes the real end down; follow it until the rows have settled
    // or the reader scrolls.
    Timer {
        id: holdingEnd
        interval: win.settleMs
    }

    Timer {
        id: holdingRow
        interval: win.settleMs
    }

    Timer {
        id: holdingPlace
        interval: win.settleMs
    }

    readonly property real lineStep: page.bodyLineHeight * 4.5
    readonly property real pageStep: blocks.height * 0.9

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut {
        sequences: ["J", "Down"]
        enabled: !win.typing
        onActivated: win.outlineKeys ? outlinePane.moveSelection(1) : scroller.pressKey(win.lineStep)
    }
    Shortcut {
        sequences: ["K", "Up"]
        enabled: !win.typing
        onActivated: win.outlineKeys ? outlinePane.moveSelection(-1) : scroller.pressKey(-win.lineStep)
    }
    Shortcut { sequences: ["Space", "PgDown"]; enabled: !win.typing; onActivated: scroller.pressKey(win.pageStep) }
    Shortcut { sequences: ["Shift+Space", "PgUp"]; enabled: !win.typing; onActivated: scroller.pressKey(-win.pageStep) }
    Shortcut { sequence: "H"; enabled: !win.typing; onActivated: win.scrollSideways(-1) }
    Shortcut { sequence: "L"; enabled: !win.typing; onActivated: win.scrollSideways(1) }
    Shortcut { sequences: ["G", "Home"]; enabled: !win.typing; onActivated: win.jumpTo(false) }
    Shortcut { sequences: ["Shift+G", "End"]; enabled: !win.typing; onActivated: win.jumpTo(true) }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.reload() }
    Shortcut { sequence: "T"; enabled: !win.typing && win.hasBlocks; onActivated: win.panels.toggleOutline() }
    Shortcut { sequence: "/"; enabled: !win.typing && win.hasBlocks; onActivated: win.panels.openSearch() }
    Shortcut { sequence: "Ctrl+F"; enabled: win.hasBlocks; onActivated: win.panels.openSearch() }
    Shortcut {
        sequences: ["N", "Return", "Enter"]
        enabled: !win.typing && (win.outlineKeys || win.searchOpen)
        onActivated: win.outlineKeys ? outlinePane.chooseSelected() : backend.search.next()
    }
    Shortcut {
        sequences: ["Shift+N", "Shift+Return", "Shift+Enter"]
        enabled: !win.typing && win.searchOpen && !win.outlineKeys
        onActivated: backend.search.previous()
    }
    Shortcut { sequence: "Escape"; enabled: !win.typing && !help.opened; onActivated: win.panels.stepBack() }
    Shortcut { sequence: "Ctrl+O"; onActivated: backend.pickFile() }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; onActivated: backend.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: backend.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: backend.resetZoom() }

    Connections {
        target: backend
        function onAnchorRequested(row) { win.showRow(row, ListView.Beginning) }
        function onZoomChanged() { zoomBadge.show() }
    }

    // Another document starts at rest, whatever moved or held the last one.
    Connections {
        target: backend.model
        function onModelReset() {
            scroller.stop()
            win.letGo()
        }
    }

    // A key released in another window is never heard of here.
    onActiveChanged: {
        if (!active)
            scroller.releaseKey()
    }

    Connections {
        target: backend.search
        function onJumpRequested(row) { win.revealRow(row) }
    }

    Connections {
        target: win.panels
        function onOutlineSelectionRequested() { outlinePane.selectCurrent() }
        function onSearchFocusRequested() { searchBar.activate() }
        function onPageFocusRequested() { blocks.forceActiveFocus() }
    }

    Binding {
        target: win.panels
        property: "outlineDocked"
        value: win.outlineDocked
    }

    Binding {
        target: backend.outline
        property: "topRow"
        value: win.topRow
    }

    // Right-to-left languages mirror the window's chrome; the document's
    // blocks follow their own text's direction instead.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        OutlinePane {
            id: outlinePane
            objectName: "outline"
            z: 2
            visible: win.outlineShown
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: win.outlineWidth
            reader: page
            outline: backend.outline
            keyboardActive: win.outlineKeys
            onEntryChosen: row => win.chooseOutlineEntry(row)
        }

        // Over a narrow window the table of contents covers the page; a
        // click beside it closes it.
        MouseArea {
            objectName: "outlineScrim"
            z: 1
            anchors.fill: parent
            visible: win.outlineShown && !win.outlineDocked
            onClicked: win.panels.stepBack()

            Rectangle {
                anchors.fill: parent
                color: Qt.alpha("black", theme.light ? 0.12 : 0.3)
            }
        }

        ListView {
            id: blocks
            objectName: "blocks"
            anchors.left: win.outlineShown && win.outlineDocked ? outlinePane.right : parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            visible: win.hasBlocks
            model: backend.model
            // Only the rows on screen exist, and scrolled-off rows are reused
            // rather than destroyed, so a long document costs what one screen does.
            reuseItems: true
            cacheBuffer: Math.round(height / 2)
            topMargin: Math.round(page.bodySize * 2.6) + (win.searchOpen ? searchBar.height : 0)
            // The search bar takes room above the document rather than covering
            // its first lines; a page read from the top stays at the top as the
            // margin grows or shrinks.
            property real previousTopMargin: topMargin
            onTopMarginChanged: {
                const wasAtTop = contentY <= originY - previousTopMargin + 1
                const top = originY - topMargin
                if (wasAtTop || contentY < top)
                    contentY = top
                previousTopMargin = topMargin
            }
            bottomMargin: Math.round(page.bodySize * 4)
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            onContentHeightChanged: win.holdOn()
            onOriginYChanged: win.holdOn()
            onMovementStarted: {
                scroller.stop()
                win.letGo()
            }
            ScrollBar.vertical: ScrollBar {
                onPressedChanged: {
                    scroller.stop()
                    win.letGo()
                }
            }
            focus: true
            Keys.onReleased: event => {
                if (!event.isAutoRepeat)
                    scroller.releaseKey()
            }

            // Together these three keep every wheel event from the list's own
            // wheel handling. The last declared hears an event first, so
            // the fingers' handler knows whether a mouse's wheel turned.
            //
            // Sideways there is nothing to scroll, but a gesture may start so.
            WheelHandler {
                orientation: Qt.Horizontal
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            }
            // Fingers on a touchpad, and what scrolls evenly like them but
            // without a gesture's end, such as a trackpoint.
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    if (event.phase === Qt.ScrollEnd)
                        scroller.liftFingers()
                    else if (!notches.active)
                        scroller.moveFingers(-event.pixelDelta.y)
                }
            }
            WheelHandler {
                id: notches
                onWheel: event => scroller.turnWheel(event.angleDelta.y)
            }

            // A click in the page gives the keyboard back to the page, so N
            // and the arrows work after a click out of the search field.
            TapHandler {
                onPressedChanged: {
                    if (pressed)
                        scroller.stop()
                }
                onTapped: {
                    win.panels.focusPage()
                    blocks.forceActiveFocus()
                }
            }

            delegate: DelegateChooser {
                role: "kind"
                DelegateChoice { roleValue: "heading"; HeadingBlock { reader: page } }
                DelegateChoice { roleValue: "paragraph"; ParagraphBlock { reader: page } }
                DelegateChoice { roleValue: "listItem"; ListItemBlock { reader: page } }
                DelegateChoice { roleValue: "code"; CodeBlock { reader: page } }
                DelegateChoice { roleValue: "mermaid"; MermaidBlock { reader: page } }
                DelegateChoice { roleValue: "table"; TableBlock { reader: page } }
                DelegateChoice { roleValue: "image"; ImageBlock { reader: page } }
                DelegateChoice { roleValue: "rule"; RuleBlock { reader: page } }
                DelegateChoice { roleValue: "html"; HtmlBlock { reader: page } }
            }
        }

        // No document, an error, or an empty file: a message in the middle,
        // never a blank window.
        ColumnLayout {
            id: notice
            objectName: "notice"
            visible: !win.hasBlocks && !backend.loading
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * win.smallestSideMargin, 520)
            spacing: 14

            readonly property bool failed: backend.errorText !== ""
            readonly property bool empty: backend.filePath !== "" && !failed

            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 72
                Layout.preferredHeight: 72
                Layout.bottomMargin: 8
                visible: !notice.failed
                source: "qrc:/md-lectern.svg"
                sourceSize.width: 144
                sourceSize.height: 144
            }
            Label {
                objectName: "noticeTitle"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: notice.failed ? qsTr("Could not open the file")
                    : notice.empty ? qsTr("This file is empty")
                    : "MD Lectern"
                font.pixelSize: Math.round(page.bodySize * 1.6)
                font.bold: true
                color: notice.failed ? theme.colors.red : theme.foreground
            }
            Label {
                objectName: "noticeText"
                textFormat: Text.PlainText
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: notice.failed ? backend.errorText
                    : notice.empty ? backend.filePath
                    : qsTr("Open a Markdown file to start reading.")
                font.pixelSize: page.bodySize
                color: page.quoteText
            }
            Button {
                id: openButton
                objectName: "openButton"
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 10
                text: notice.failed || notice.empty ? qsTr("Open another file …") : qsTr("Open file …")
                highlighted: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: backend.pickFile()
                // A highlighted button colors its caption by Material's own
                // rule, which can't read on every accent.
                contentItem: Label {
                    textFormat: Text.PlainText
                    text: openButton.text
                    font: openButton.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Ctrl+O opens a file, ? shows every shortcut")
                font.pixelSize: page.smallSize
                color: page.quoteText
                opacity: 0.75
            }
        }

        SearchBar {
            id: searchBar
            objectName: "searchBar"
            z: 3
            visible: win.searchOpen
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 12
            anchors.rightMargin: 20
            width: Math.min(implicitWidth, blocks.width - 40)
            reader: page
            search: backend.search
            fromRow: win.topRow
            onCloseRequested: win.panels.closeSearch()
        }

        BusyIndicator {
            anchors.centerIn: parent
            running: backend.loading && !win.hasBlocks
            visible: running
        }

        // An error while a document is shown (a failed reload, the file
        // chooser) must not hide the document: it shows as a strip instead.
        Rectangle {
            objectName: "errorStrip"
            visible: win.hasBlocks && backend.errorText !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            width: Math.min(parent.width - 32, stripText.implicitWidth + 40)
            height: stripText.implicitHeight + 20
            radius: theme.radius
            color: Qt.tint(theme.background, Qt.alpha(theme.colors.red, 0.18))
            border.color: theme.colors.red

            Label {
                id: stripText
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: backend.errorText
            }
        }

        // The zoom level, briefly, after it changes.
        Rectangle {
            id: zoomBadge
            objectName: "zoomBadge"
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 16
            width: zoomLabel.implicitWidth + 28
            height: zoomLabel.implicitHeight + 14
            radius: theme.radius
            color: theme.colors.selection
            opacity: 0
            visible: opacity > 0

            function show() {
                fade.stop()
                opacity = 1
                fade.start()
            }

            Label {
                id: zoomLabel
                textFormat: Text.PlainText
                anchors.centerIn: parent
                // Formatted in the language's locale, so it follows a switch.
                text: qsTr("%1 %").arg(Math.round(backend.zoom * 100).toLocaleString(Qt.locale(translator.language), "f", 0))
            }

            SequentialAnimation {
                id: fade
                PauseAnimation { duration: 900 }
                NumberAnimation { target: zoomBadge; property: "opacity"; to: 0; duration: 300 }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 28
        background: Rectangle {
            color: theme.background
            border.width: 1
            border.color: page.border
            radius: theme.radius
        }
        // Material dims a dark window with a light grey; darken it instead,
        // as the table of contents does over a narrow page.
        Overlay.modal: Rectangle {
            color: Qt.alpha("black", theme.light ? 0.25 : 0.5)
        }

        ColumnLayout {
            spacing: 10
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                textFormat: Text.PlainText
                Layout.bottomMargin: 6
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 20
                font.bold: true
            }

            Repeater {
                model: [
                    { keys: "J / ↓", action: qsTr("Scroll down") },
                    { keys: "K / ↑", action: qsTr("Scroll up") },
                    { keys: qsTr("Space / PgDn"), action: qsTr("Next page") },
                    { keys: qsTr("Shift+Space / PgUp"), action: qsTr("Previous page") },
                    { keys: qsTr("H / L · Shift+Wheel"), action: qsTr("Move a wide block sideways") },
                    { keys: qsTr("G / Home"), action: qsTr("Go to the top") },
                    { keys: qsTr("Shift+G / End"), action: qsTr("Go to the end") },
                    { keys: "T", action: qsTr("Show or hide the contents") },
                    { keys: "/ · Ctrl+F", action: qsTr("Find in the document") },
                    { keys: "N / Enter", action: qsTr("Next match") },
                    { keys: "Shift+N / Shift+Enter", action: qsTr("Previous match") },
                    { keys: qsTr("Esc"), action: qsTr("Close the search or the contents") },
                    { keys: "R", action: qsTr("Reload the file") },
                    { keys: "Ctrl+O", action: qsTr("Open a file") },
                    { keys: "Ctrl++ / Ctrl+-", action: qsTr("Larger or smaller text") },
                    { keys: "Ctrl+0", action: qsTr("Original text size") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 150
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action; textFormat: Text.PlainText }
                }
            }
        }
    }
}
