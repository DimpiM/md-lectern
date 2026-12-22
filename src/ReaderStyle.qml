import QtQuick

// Sizes and colors the blocks share, so every block reads as one page. The
// window fills in the desktop's text size, the zoom, the column width and the
// theme; everything else derives from those.
QtObject {
    id: style

    property int baseSize: 12
    property real zoom: 1
    property real columnWidth: 640
    property real pixelRatio: 1

    property color background: "black"
    property color text: "white"
    property color accent: "yellow"
    property color muted: "gray"
    property color border: "gray"
    property color selection: "gray"

    // Reading text sits a little above the desktop's UI text, which is sized
    // for bars and menus rather than long paragraphs.
    readonly property real readingScale: 1.3
    readonly property int bodySize: Math.max(8, Math.round(baseSize * readingScale * zoom))
    readonly property int smallSize: Math.round(bodySize * 0.82)
    readonly property int codeSize: Math.round(bodySize * 0.88)
    readonly property string monoFamily: "monospace"
    // Line pitch in em, as GitHub sets it. QML's proportional line height
    // multiplies the font's own line box (about 1.2 em for Inter), not the
    // pixel size, so the factors below divide that box out again. Qt rounds
    // a line's box up to whole pixels, while FontMetrics keeps the fraction.
    readonly property real bodyLineEm: 1.5
    readonly property real codeLineEm: 1.45
    readonly property real headingLineEm: 1.25
    readonly property real fontLineBox: Math.ceil(bodyMetrics.height) / bodySize
    readonly property real lineHeight: bodyLineEm / fontLineBox
    readonly property real headingLineHeight: headingLineEm / fontLineBox
    readonly property real codeLineHeight: codeLineEm * codeSize / Math.ceil(codeMetrics.height)
    // About 75 characters a line: the room the text needs before anything
    // else may sit beside it. Measured on ordinary prose, since a font's
    // average character width counts capitals and wide glyphs alike.
    readonly property real comfortableColumnWidth: Math.ceil(sampleLine.advanceWidth)
    // How wide pictures are decoded: at least the column's own pixels, in
    // steps that double, so dragging the window's edge from the narrowest to
    // the widest decodes a picture again only a few times.
    readonly property int smallestDecodeWidth: 1024
    readonly property int decodeWidth: smallestDecodeWidth
        * Math.pow(2, Math.max(0, Math.ceil(Math.log2(columnWidth * pixelRatio / smallestDecodeWidth))))
    readonly property real bodyLineHeight: Math.round(bodySize * bodyLineEm)

    readonly property int paragraphGap: Math.round(bodySize * 0.95)
    readonly property int itemGap: Math.round(bodySize * 0.3)
    readonly property int quoteIndent: Math.round(bodySize * 1.2)
    readonly property int listIndent: Math.round(bodySize * 1.7)
    readonly property int codePadding: Math.round(bodySize * 0.9)

    // Quiet surfaces mixed from the theme, so they work on light and dark.
    readonly property color quoteText: Qt.tint(text, Qt.alpha(background, 0.28))
    readonly property color quoteBar: Qt.tint(background, Qt.alpha(accent, 0.55))
    readonly property color codeBackground: Qt.tint(background, Qt.alpha(text, 0.055))
    readonly property color inlineCodeBackground: Qt.tint(background, Qt.alpha(text, 0.11))
    readonly property color zebra: Qt.tint(background, Qt.alpha(text, 0.035))
    readonly property color tableHeader: Qt.tint(background, Qt.alpha(text, 0.08))
    readonly property color link: accent
    // Search marks: every match quietly, the current one in the accent.
    // Opaque mixes, since Qt's rich text takes no transparent colors.
    readonly property color matchBackground: Qt.tint(background, Qt.alpha(accent, 0.32))
    property color currentMatchText: "black"

    // Prepended to every piece of rich text: Qt's rich text takes a style
    // sheet, so inline code and links get the theme without the parser
    // knowing any colors. Inline code is a little smaller, or the monospace
    // font's taller line box pushes its line away from the others, and keeps
    // its runs of spaces, which rich text would otherwise fold into one.
    readonly property string matchRules: ".match { background-color: " + matchBackground + "; }"
        + ".current { background-color: " + accent + "; color: " + currentMatchText + "; }"
    // For verbatim blocks, which carry their own colors and need only the marks.
    readonly property string matchStyle: "<style>" + matchRules + "</style>"
    readonly property string richTextStyle: "<style>"
        + matchRules
        + "code { font-family: '" + monoFamily + "'; font-size: " + codeSize + "px; background-color: " + inlineCodeBackground
        + "; color: " + text + "; white-space: pre-wrap; }"
        + "a { color: " + link + "; text-decoration: none; }"
        + "</style>"

    readonly property var headingScales: [2.0, 1.55, 1.28, 1.12, 1.0, 0.9]

    function headingSize(level) {
        return Math.round(bodySize * headingScales[Math.max(1, Math.min(6, level)) - 1])
    }

    readonly property FontMetrics bodyMetrics: FontMetrics {
        font.pixelSize: style.bodySize
    }

    readonly property FontMetrics codeMetrics: FontMetrics {
        font.family: style.monoFamily
        font.pixelSize: style.codeSize
    }

    readonly property TextMetrics sampleLine: TextMetrics {
        font.pixelSize: style.bodySize
        // 75 characters of plain English prose.
        text: "A line of this length reads easily, and the eye quickly finds the next one."
    }
}
