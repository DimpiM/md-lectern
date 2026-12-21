#include "richtext.h"

#include <QHash>
#include <QRegularExpression>

namespace {

const QChar replacementCharacter(QChar::ReplacementCharacter);
constexpr char32_t highestCodePoint = 0x10FFFF;
constexpr int decimalBase = 10;
constexpr int hexadecimalBase = 16;

// The named entities people actually type in Markdown. HTML knows over two
// thousand; a name missing here is shown as written, which stays readable.
const QHash<QString, QString> &namedEntities() {
    static const QHash<QString, QString> entities = {
        {QStringLiteral("amp"), QStringLiteral("&")},
        {QStringLiteral("lt"), QStringLiteral("<")},
        {QStringLiteral("gt"), QStringLiteral(">")},
        {QStringLiteral("quot"), QStringLiteral("\"")},
        {QStringLiteral("apos"), QStringLiteral("'")},
        {QStringLiteral("nbsp"), QString(QChar(0x00A0))},
        {QStringLiteral("shy"), QString(QChar(0x00AD))},
        {QStringLiteral("copy"), QString(QChar(0x00A9))},
        {QStringLiteral("reg"), QString(QChar(0x00AE))},
        {QStringLiteral("trade"), QString(QChar(0x2122))},
        {QStringLiteral("deg"), QString(QChar(0x00B0))},
        {QStringLiteral("plusmn"), QString(QChar(0x00B1))},
        {QStringLiteral("times"), QString(QChar(0x00D7))},
        {QStringLiteral("divide"), QString(QChar(0x00F7))},
        {QStringLiteral("middot"), QString(QChar(0x00B7))},
        {QStringLiteral("sect"), QString(QChar(0x00A7))},
        {QStringLiteral("para"), QString(QChar(0x00B6))},
        {QStringLiteral("euro"), QString(QChar(0x20AC))},
        {QStringLiteral("pound"), QString(QChar(0x00A3))},
        {QStringLiteral("yen"), QString(QChar(0x00A5))},
        {QStringLiteral("cent"), QString(QChar(0x00A2))},
        {QStringLiteral("hellip"), QString(QChar(0x2026))},
        {QStringLiteral("ndash"), QString(QChar(0x2013))},
        {QStringLiteral("mdash"), QString(QChar(0x2014))},
        {QStringLiteral("lsquo"), QString(QChar(0x2018))},
        {QStringLiteral("rsquo"), QString(QChar(0x2019))},
        {QStringLiteral("sbquo"), QString(QChar(0x201A))},
        {QStringLiteral("ldquo"), QString(QChar(0x201C))},
        {QStringLiteral("rdquo"), QString(QChar(0x201D))},
        {QStringLiteral("bdquo"), QString(QChar(0x201E))},
        {QStringLiteral("laquo"), QString(QChar(0x00AB))},
        {QStringLiteral("raquo"), QString(QChar(0x00BB))},
        {QStringLiteral("larr"), QString(QChar(0x2190))},
        {QStringLiteral("rarr"), QString(QChar(0x2192))},
        {QStringLiteral("uarr"), QString(QChar(0x2191))},
        {QStringLiteral("darr"), QString(QChar(0x2193))},
        {QStringLiteral("harr"), QString(QChar(0x2194))},
        {QStringLiteral("auml"), QString(QChar(0x00E4))},
        {QStringLiteral("ouml"), QString(QChar(0x00F6))},
        {QStringLiteral("uuml"), QString(QChar(0x00FC))},
        {QStringLiteral("Auml"), QString(QChar(0x00C4))},
        {QStringLiteral("Ouml"), QString(QChar(0x00D6))},
        {QStringLiteral("Uuml"), QString(QChar(0x00DC))},
        {QStringLiteral("szlig"), QString(QChar(0x00DF))},
    };
    return entities;
}

bool isValidCodePoint(char32_t codePoint) {
    const bool isSurrogate = codePoint >= 0xD800 && codePoint <= 0xDFFF;
    return codePoint != 0 && codePoint <= highestCodePoint && !isSurrogate;
}

QString decodeNumericEntity(const QString &digits) {
    const bool isHexadecimal = digits.startsWith(QLatin1Char('x'), Qt::CaseInsensitive);
    bool parsed = false;
    const uint codePoint = isHexadecimal ? digits.mid(1).toUInt(&parsed, hexadecimalBase)
                                         : digits.toUInt(&parsed, decimalBase);
    if (!parsed || !isValidCodePoint(codePoint))
        return replacementCharacter;
    const char32_t character = codePoint;
    return QString::fromUcs4(&character, 1);
}

} // namespace

namespace RichText {

QString escape(const QString &text) {
    return text.toHtmlEscaped();
}

QString decodeEntity(const QString &entity) {
    if (!entity.startsWith(QLatin1Char('&')) || !entity.endsWith(QLatin1Char(';')))
        return entity;
    const QString name = entity.mid(1, entity.size() - 2);
    if (name.startsWith(QLatin1Char('#')))
        return decodeNumericEntity(name.mid(1));
    return namedEntities().value(name, entity);
}

bool isSafeLinkTarget(const QString &href) {
    // Browsers drop control characters and spaces inside a scheme
    // ("java\tscript:"), so a target holding any of them is refused outright
    // rather than second-guessing how the opener would read it.
    static const QRegularExpression controlOrSpace(QStringLiteral("[\\x00-\\x20\\x7F]"));
    static const QRegularExpression scheme(QStringLiteral("^([A-Za-z][A-Za-z0-9+.-]*):"));
    if (href.isEmpty() || href.contains(controlOrSpace) || href.startsWith(QLatin1String("//")))
        return false;
    const QRegularExpressionMatch match = scheme.match(href);
    if (!match.hasMatch())
        return true;
    const QString name = match.captured(1).toLower();
    return name == QLatin1String("http") || name == QLatin1String("https")
           || name == QLatin1String("mailto");
}

QString withCodeStyle(const QString &richText, const QString &css) {
    QString styled = richText;
    return styled.replace(codeOpenTag,
                          QStringLiteral("<code style=\"%1\">").arg(escape(css)));
}

} // namespace RichText
