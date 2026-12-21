#pragma once

#include <QHash>
#include <QString>

// Hands out heading anchors the way GitHub does, so "#anchor" links written
// for a README on GitHub land on the same heading here. One instance per
// document: the second "Usage" heading becomes "usage-1", the third "usage-2".
class HeadingAnchors {
public:
    // The anchor for the next heading with this text, unique in the document.
    QString claim(const QString &headingText);

    // The anchor before duplicates are counted: lower case, letters, digits,
    // "-" and "_" kept, each space turned into "-", everything else dropped.
    static QString slug(const QString &headingText);

private:
    QHash<QString, int> m_occurrences;
};
