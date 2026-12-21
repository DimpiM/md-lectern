#pragma once

#include <QMetaType>
#include <QString>
#include <functional>

// A message for the reader, kept as the way to write it rather than as text.
// Calling it translates it then, so a message shown before a language switch
// follows the switch instead of staying in the language it was made in. Write
// one as a lambda around tr(), capturing the arguments it fills in.
using DeferredMessage = std::function<QString()>;

Q_DECLARE_METATYPE(DeferredMessage)
