#pragma once

#include <QString>

#include <string_view>

namespace kumori {

// The keyboard layout the player has switched on, as GeForce NOW names it, for example "fr-FR".
// "en-US" when it cannot be read or GeForce NOW has nothing like it. For the interface's thread;
// takes a few milliseconds.
QString keyboardLayout();

// The nearest one GeForce NOW knows to a Windows locale, for example "de-CH" or "es-AR".
std::string_view gfnKeyboardLayoutFor(std::string_view locale);

#ifndef Q_OS_WIN
// The same for a layout by the name XKB gives it, for example "German (Switzerland)".
QString gfnKeyboardLayout(const QString& xkbName);

// And by its short names, for example "ch" and "fr".
std::string_view gfnKeyboardLayout(std::string_view layout, std::string_view variant);
#endif

} // namespace kumori
