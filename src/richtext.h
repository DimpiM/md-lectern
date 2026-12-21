#pragma once

#include <QString>

// Helpers for the small, safe subset of Qt rich text the parser writes:
// <b>, <i>, <s>, <code>, <a href> and <br>. Every bit of document text is
// escaped before it lands between these tags, so the tags are the only markup
// a block's rich text can ever contain.
namespace RichText {

// The exact tag that opens an inline code span. Document text is always
// escaped, so this string only ever appears where the parser put it, and the
// view can find it to give code spans the theme's colors (see withCodeStyle).
inline const QString codeOpenTag = QStringLiteral("<code>");

// Escapes text for use between tags or inside a double-quoted attribute.
QString escape(const QString &text);

// The character an HTML entity such as "&amp;", "&#228;" or "&#xE4;" stands
// for. md4c reports entities verbatim and has no table of names, so a name
// this function does not know comes back unchanged, and the reader sees what
// the author wrote rather than nothing.
QString decodeEntity(const QString &entity);

// Whether a link target may become a clickable link: http, https and mailto
// URLs, relative paths and "#anchor" jumps. Anything else (javascript:, data:,
// file:, protocol-relative "//host") stays plain text, so a document cannot
// make the reader run or open something by clicking.
bool isSafeLinkTarget(const QString &href);

// Returns richText with every inline code span carrying the given CSS, e.g.
// "color:#f38ba8;background-color:#313244", so the view can tint code spans
// from the live theme without the parser knowing any colors.
QString withCodeStyle(const QString &richText, const QString &css);

} // namespace RichText
