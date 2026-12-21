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
    title: backend.title !== "" ? qsTr("%1 – MD Quill").arg(backend.title) : "MD Quill"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool hasBlocks: blocks.count > 0
    // The space beside the column never drops below this, so text doesn't
    // touch the window's edge in a narrow window.
    readonly property int sideMargin: Math.round(page.bodySize * 1.6)

    ReaderStyle {
        id: page
        baseSize: textSize.baseSize
        zoom: backend.zoom
        columnWidth: Math.max(120, Math.min(maxColumnWidth, blocks.width - 2 * win.sideMargin))
        background: theme.background
        text: theme.foreground
        accent: theme.accent
        muted: theme.colors.muted
        selection: theme.colors.selection
        border: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.16))
    }

    // Scrolls by a distance, eased, and from where a running scroll is
    // heading, so a held key keeps its pace.
    function scrollBy(distance) {
        holdingEnd.stop()
        const top = blocks.originY - blocks.topMargin
        const bottom = Math.max(top, lastContentY())
        const from = scrolling.running ? scrolling.to : blocks.contentY
        scrolling.stop()
        scrolling.to = Math.max(top, Math.min(bottom, from + distance))
        scrolling.start()
    }

    function lastContentY() {
        return blocks.originY + blocks.contentHeight + blocks.bottomMargin - blocks.height
    }

    function jumpTo(end) {
        scrolling.stop()
        // Positioning makes the rows at that end, so the list knows their
        // true heights, but it stops short of the list's margins.
        if (end) {
            blocks.positionViewAtEnd()
            stickToEnd()
            holdingEnd.restart()
        } else {
            holdingEnd.stop()
            blocks.positionViewAtBeginning()
            blocks.contentY = blocks.originY - blocks.topMargin
        }
    }

    function stickToEnd() {
        blocks.contentY = Math.max(blocks.originY - blocks.topMargin, lastContentY())
    }

    // Rows made at the end only learn their wrapped height a moment later,
    // which pushes the real end down; follow it until the rows have settled
    // or the reader scrolls.
    Timer {
        id: holdingEnd
        interval: 400
    }

    NumberAnimation {
        id: scrolling
        target: blocks
        property: "contentY"
        duration: 140
        easing.type: Easing.OutCubic
    }

    readonly property real lineStep: page.bodyLineHeight * 3
    readonly property real pageStep: blocks.height * 0.9

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequences: ["J", "Down"]; onActivated: win.scrollBy(win.lineStep) }
    Shortcut { sequences: ["K", "Up"]; onActivated: win.scrollBy(-win.lineStep) }
    Shortcut { sequences: ["Space", "PgDown"]; onActivated: win.scrollBy(win.pageStep) }
    Shortcut { sequences: ["Shift+Space", "PgUp"]; onActivated: win.scrollBy(-win.pageStep) }
    Shortcut { sequences: ["G", "Home"]; onActivated: win.jumpTo(false) }
    Shortcut { sequences: ["Shift+G", "End"]; onActivated: win.jumpTo(true) }
    Shortcut { sequence: "R"; onActivated: backend.reload() }
    Shortcut { sequence: "Ctrl+O"; onActivated: backend.pickFile() }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; onActivated: backend.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: backend.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: backend.resetZoom() }

    Connections {
        target: backend
        function onAnchorRequested(row) {
            scrolling.stop()
            blocks.positionViewAtIndex(row, ListView.Beginning)
        }
        function onZoomChanged() { zoomBadge.show() }
    }

    // Right-to-left languages mirror the window's chrome; the document's
    // blocks follow their own text's direction instead.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ListView {
            id: blocks
            objectName: "blocks"
            anchors.fill: parent
            visible: win.hasBlocks
            model: backend.model
            // Only the rows on screen exist, and scrolled-off rows are reused
            // rather than destroyed, so a long document costs what one screen does.
            reuseItems: true
            cacheBuffer: Math.round(height / 2)
            topMargin: Math.round(page.bodySize * 2.6)
            bottomMargin: Math.round(page.bodySize * 4)
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            onContentHeightChanged: if (holdingEnd.running) win.stickToEnd()
            onOriginYChanged: if (holdingEnd.running) win.stickToEnd()
            onMovementStarted: holdingEnd.stop()
            ScrollBar.vertical: ScrollBar { }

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
            width: Math.min(parent.width - 2 * win.sideMargin, 520)
            spacing: 14

            readonly property bool failed: backend.errorText !== ""
            readonly property bool empty: backend.filePath !== "" && !failed

            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 72
                Layout.preferredHeight: 72
                Layout.bottomMargin: 8
                visible: !notice.failed
                source: "qrc:/md-quill.svg"
                sourceSize.width: 144
                sourceSize.height: 144
            }
            Label {
                objectName: "noticeTitle"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: notice.failed ? qsTr("Could not open the file")
                    : notice.empty ? qsTr("This file is empty")
                    : "MD Quill"
                font.pixelSize: Math.round(page.bodySize * 1.6)
                font.bold: true
                color: notice.failed ? theme.colors.red : theme.foreground
            }
            Label {
                objectName: "noticeText"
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
                    text: openButton.text
                    font: openButton.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Ctrl+O opens a file, ? shows every shortcut")
                font.pixelSize: page.smallSize
                color: page.quoteText
                opacity: 0.75
            }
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
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 10
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.bottomMargin: 6
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 20
                font.bold: true
            }

            Repeater {
                model: [
                    { keys: "J / ↓", action: qsTr("Scroll down") },
                    { keys: "K / ↑", action: qsTr("Scroll up") },
                    { keys: "Space", action: qsTr("Next page") },
                    { keys: "Shift+Space", action: qsTr("Previous page") },
                    { keys: "G", action: qsTr("Go to the top") },
                    { keys: "Shift+G", action: qsTr("Go to the end") },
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
                        Layout.preferredWidth: 150
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
