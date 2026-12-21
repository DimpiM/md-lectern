#include "textsearch.h"

#include "richtext.h"

namespace {

const QString lineBreakTagName = QStringLiteral("br");
// Longer than any entity the parser or the highlighter writes ("&#x10FFFF;").
constexpr int longestEntity = 12;

// A piece of rich text: a tag, or one visible character (which may be an
// entity spelled with several characters).
struct Piece {
    qsizetype start = 0;
    qsizetype end = 0;
    bool isTag = false;
};

bool isLineBreakTag(QStringView tag) {
    // "<br>", "<br/>" and "<br />", in any case.
    QStringView name = tag.mid(1, tag.size() - 2).trimmed();
    if (name.endsWith(QLatin1Char('/')))
        name.chop(1);
    return name.trimmed().compare(lineBreakTagName, Qt::CaseInsensitive) == 0;
}

qsizetype entityEnd(const QString &html, qsizetype ampersand) {
    const qsizetype limit = std::min(html.size(), ampersand + longestEntity);
    for (qsizetype i = ampersand + 1; i < limit; ++i) {
        const QChar character = html[i];
        if (character == QLatin1Char(';'))
            return i > ampersand + 1 ? i + 1 : -1;
        if (!character.isLetterOrNumber() && character != QLatin1Char('#'))
            return -1;
    }
    return -1;
}

// Splits rich text into tags and visible characters, and spells out what the
// reader sees, with each visible character's piece.
struct Tokens {
    QList<Piece> pieces;
    QString visible;
    // For each character of `visible`, the index of its piece.
    QList<qsizetype> pieceOfVisible;
};

Tokens tokenize(const QString &html) {
    Tokens tokens;
    qsizetype i = 0;
    while (i < html.size()) {
        const QChar character = html[i];
        if (character == QLatin1Char('<')) {
            const qsizetype close = html.indexOf(QLatin1Char('>'), i);
            const qsizetype end = close < 0 ? html.size() : close + 1;
            tokens.pieces.append({i, end, true});
            if (isLineBreakTag(QStringView(html).mid(i, end - i))) {
                tokens.visible += QLatin1Char('\n');
                tokens.pieceOfVisible.append(tokens.pieces.size() - 1);
            }
            i = end;
            continue;
        }
        qsizetype end = i + 1;
        QString shown(character);
        if (character == QLatin1Char('&')) {
            if (const qsizetype entity = entityEnd(html, i); entity > 0) {
                end = entity;
                shown = RichText::decodeEntity(html.mid(i, end - i));
            }
        }
        tokens.pieces.append({i, end, false});
        for (qsizetype k = 0; k < shown.size(); ++k) {
            tokens.visible += shown[k];
            tokens.pieceOfVisible.append(tokens.pieces.size() - 1);
        }
        i = end;
    }
    return tokens;
}

// The start of every occurrence of the query in the text, without overlaps.
QList<qsizetype> occurrences(const QString &text, const QString &query) {
    QList<qsizetype> starts;
    if (query.isEmpty())
        return starts;
    for (qsizetype at = text.indexOf(query, 0, Qt::CaseInsensitive); at >= 0;
         at = text.indexOf(query, at + query.size(), Qt::CaseInsensitive))
        starts.append(at);
    return starts;
}

} // namespace

namespace TextSearch {

int countMatches(const QString &text, const QString &query) {
    return int(occurrences(text, query).size());
}

QList<Match> findMatches(const BlockList &blocks, const QString &query, const QSet<QString> &drawnDiagrams) {
    QList<Match> matches;
    if (query.isEmpty())
        return matches;
    for (qsizetype row = 0; row < blocks.size(); ++row) {
        const Block &block = blocks[row];
        if (block.type == BlockType::Mermaid && drawnDiagrams.contains(block.plainText))
            continue;
        const int count = countShownMatches(block, query);
        for (int occurrence = 0; occurrence < count; ++occurrence)
            matches.append({int(row), occurrence});
    }
    return matches;
}

int countShownMatches(const Block &block, const QString &query) {
    switch (block.type) {
    case BlockType::Image:
        return 0;
    case BlockType::Table: {
        int count = 0;
        for (const QStringList &cells : tableGrid(block))
            for (const QString &cell : cells)
                count += countMatches(visibleText(cell), query);
        return count;
    }
    default:
        return countMatches(block.plainText, query);
    }
}

QList<QStringList> tableGrid(const Block &block) {
    QList<QStringList> grid{block.tableHeader};
    const qsizetype width = block.tableHeader.size();
    for (QStringList cells : block.tableRows) {
        while (cells.size() < width)
            cells << QString();
        grid << cells.mid(0, width);
    }
    return grid;
}

QString visibleText(const QString &richText) {
    return tokenize(richText).visible;
}

QString markMatches(const QString &richText, const QString &query, int current, int firstOccurrence) {
    const Tokens tokens = tokenize(richText);
    const QList<qsizetype> starts = occurrences(tokens.visible, query);
    if (starts.isEmpty())
        return richText;

    // Which occurrence each piece belongs to, or -1. A piece showing several
    // characters (an entity) belongs to the occurrence of its first one.
    QList<int> occurrenceOfPiece(tokens.pieces.size(), -1);
    for (qsizetype n = 0; n < starts.size(); ++n) {
        for (qsizetype v = starts[n]; v < starts[n] + query.size(); ++v) {
            const qsizetype piece = tokens.pieceOfVisible[v];
            if (!tokens.pieces[piece].isTag && occurrenceOfPiece[piece] < 0)
                occurrenceOfPiece[piece] = firstOccurrence + int(n);
        }
    }

    QString marked;
    marked.reserve(richText.size() + starts.size() * 40);
    int open = -1;
    auto closeSpan = [&] {
        if (open >= 0)
            marked += QStringLiteral("</span>");
        open = -1;
    };
    for (qsizetype p = 0; p < tokens.pieces.size(); ++p) {
        const Piece &piece = tokens.pieces[p];
        const int occurrence = piece.isTag ? -1 : occurrenceOfPiece[p];
        // Spans never contain a tag, so they always nest inside the markup.
        if (occurrence != open)
            closeSpan();
        if (occurrence >= 0 && open < 0) {
            const QString &className = occurrence == current ? currentMatchClass : matchClass;
            marked += QStringLiteral("<span class=\"%1\">").arg(className);
            open = occurrence;
        }
        marked += QStringView(richText).mid(piece.start, piece.end - piece.start);
    }
    closeSpan();
    return marked;
}

} // namespace TextSearch
