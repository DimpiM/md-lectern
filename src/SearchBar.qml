import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Find in the document: a field, the count of matches, and which one is
// current. Typing searches from where the reader is; Enter and Shift+Enter
// step through the matches, Escape closes.
Rectangle {
    id: bar

    property ReaderStyle reader
    property var search
    // The block at the top of the page, where a new query starts looking.
    property int fromRow: 0
    readonly property bool typing: field.activeFocus

    signal closeRequested()

    // Takes the keyboard; a query left from before searches again.
    function activate() {
        field.forceActiveFocus()
        field.selectAll()
        if (field.text !== "")
            search.find(field.text, fromRow)
    }

    // In the language's own digits, so it follows a switch.
    function formatCount(count) {
        return Math.round(count).toLocaleString(Qt.locale(translator.language), "f", 0)
    }

    implicitWidth: row.implicitWidth + 2 * radius + 16
    implicitHeight: row.implicitHeight + 12
    radius: theme.radius
    color: theme.background
    border.color: reader.border

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 10
        spacing: 10

        TextField {
            id: field
            objectName: "searchField"
            Layout.fillWidth: true
            Layout.preferredWidth: Math.round(bar.reader.bodySize * 14)
            placeholderText: qsTr("Find in the document")
            Material.containerStyle: Material.Filled
            Material.roundedScale: theme.radius
            selectByMouse: true
            onTextEdited: bar.search.find(text, bar.fromRow)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    if (event.modifiers & Qt.ShiftModifier)
                        bar.search.previous()
                    else
                        bar.search.next()
                    event.accepted = true
                } else if (event.key === Qt.Key_Escape) {
                    bar.closeRequested()
                    event.accepted = true
                }
            }
        }

        Label {
            objectName: "searchCount"
            textFormat: Text.PlainText
            Layout.minimumWidth: Math.round(bar.reader.bodySize * 4)
            horizontalAlignment: Text.AlignHCenter
            font.features: { "tnum": 1 }
            text: field.text === "" ? ""
                : bar.search.matchCount === 0 ? (bar.search.searching ? "…" : qsTr("No matches"))
                : qsTr("%1 / %2").arg(bar.formatCount(bar.search.currentIndex + 1)).arg(bar.formatCount(bar.search.matchCount))
            color: bar.search.matchCount === 0 && !bar.search.searching ? theme.colors.red : bar.reader.quoteText
        }
    }
}
