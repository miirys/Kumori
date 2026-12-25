#include "app/Shortcuts.h"

#include "core/Settings.h"
#include "input/InputRecords.h"
#include "input/StreamInput.h"

#include <QHash>
#include <QKeyEvent>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

QString nameOf(StreamAction a)
{
    switch (a) {
    case StreamAction::Menu: return u"Kumori Menu"_s;
    case StreamAction::Stats: return u"Stats"_s;
    case StreamAction::Fullscreen: return u"Full Screen"_s;
    case StreamAction::Paste: return u"Paste"_s;
    case StreamAction::EndGame: return u"End Game"_s;
    default: return {};
    }
}

QString keyName(std::uint16_t vk)
{
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return QString(QChar(vk));
    if (vk >= 0x70 && vk <= 0x87) return u"F%1"_s.arg(vk - 0x6f);
    if (vk >= 0x60 && vk <= 0x69) return u"Num %1"_s.arg(vk - 0x60);
    static const QHash<int, QString> names{
        {0x08, u"Backspace"_s}, {0x09, u"Tab"_s}, {0x0d, u"Enter"_s}, {0x13, u"Pause"_s}, {0x1b, u"Esc"_s}, {0x20, u"Space"_s},
        {0x21, u"Page Up"_s}, {0x22, u"Page Down"_s}, {0x23, u"End"_s}, {0x24, u"Home"_s}, {0x25, u"Left"_s}, {0x26, u"Up"_s},
        {0x27, u"Right"_s}, {0x28, u"Down"_s}, {0x2c, u"Print Screen"_s}, {0x2d, u"Insert"_s}, {0x2e, u"Delete"_s},
        {0x6a, u"Num *"_s}, {0x6b, u"Num +"_s}, {0x6d, u"Num -"_s}, {0x6e, u"Num ."_s}, {0x6f, u"Num /"_s},
        {0xba, u";"_s}, {0xbb, u"="_s}, {0xbc, u","_s}, {0xbd, u"-"_s}, {0xbe, u"."_s}, {0xbf, u"/"_s}, {0xc0, u"`"_s},
        {0xdb, u"["_s}, {0xdc, u"\\"_s}, {0xdd, u"]"_s}, {0xde, u"'"_s},
    };
    return names.value(vk, u"Key %1"_s.arg(vk));
}

std::uint16_t modifiersOf(Qt::KeyboardModifiers m)
{
    std::uint16_t mods = 0;
    if (m & Qt::ControlModifier) mods |= ModCtrl;
    if (m & Qt::AltModifier) mods |= ModAlt;
    if (m & Qt::ShiftModifier) mods |= ModShift;
    if (m & Qt::MetaModifier) mods |= ModMeta;
    return mods;
}

// The key as the stream's input knows it: the letter the player's layout puts on it if there is one,
// else its place.
std::uint16_t keyOf(quint32 scanCode, int key)
{
    if (key >= Qt::Key_A && key <= Qt::Key_Z) return std::uint16_t(key - Qt::Key_A + 'A');
#ifdef Q_OS_WIN
    return keyFromLinux(linuxFromScan(std::uint8_t(scanCode), scanCode & 0x100));
#else
    return keyFromLinux(scanCode >= 8 ? scanCode - 8 : 0);
#endif
}

// GeForce NOW's own, without those for things Kumori doesn't do: they stay the game's.
std::vector<StreamShortcut> standardTable()
{
    auto all = defaultStreamShortcuts();
    std::erase_if(all, [](const StreamShortcut& s) { return nameOf(s.action).isEmpty(); });
    return all;
}

} // namespace

Shortcuts::Shortcuts(Settings* settings, StreamInput* input, QObject* parent)
    : QObject(parent), m_settings(settings), m_input(input), m_table(standardTable())
{
    const auto kept = settings->value("shortcuts").toMap();
    for (auto& s : m_table) {
        const auto v = kept.value(QString::number(int(s.action))).toList();
        if (v.size() == 2) s.modifiers = std::uint16_t(v[0].toUInt()), s.vk = std::uint16_t(v[1].toUInt());
    }
    apply();
}

bool Shortcuts::standard() const
{
    return std::ranges::equal(m_table, standardTable(), [](const auto& a, const auto& b) { return a.modifiers == b.modifiers && a.vk == b.vk; });
}

QVariantList Shortcuts::list() const
{
    QVariantList out;
    for (const auto& s : m_table) out << QVariantMap{{u"id"_s, int(s.action)}, {u"name"_s, nameOf(s.action)}, {u"keys"_s, keys(int(s.action))}};
    return out;
}

QString Shortcuts::keys(int id) const
{
    for (const auto& s : m_table) {
        if (int(s.action) != id) continue;
        QString out;
        if (s.modifiers & ModCtrl) out += u"Ctrl+"_s;
        if (s.modifiers & ModAlt) out += u"Alt+"_s;
        if (s.modifiers & ModShift) out += u"Shift+"_s;
#ifdef Q_OS_WIN
        if (s.modifiers & ModMeta) out += u"Win+"_s;
#else
        if (s.modifiers & ModMeta) out += u"Super+"_s;
#endif
        return out + keyName(s.vk);
    }
    return {};
}

void Shortcuts::change(int id)
{
    m_catching = m_catching == id ? -1 : id;
    emit catchingChanged();
}

void Shortcuts::stop()
{
    if (m_catching < 0) return;
    m_catching = -1;
    emit catchingChanged();
}

void Shortcuts::reset()
{
    m_table = standardTable();
    m_settings->keep("shortcuts", QVariantMap());
    apply();
    emit changed();
}

int Shortcuts::which(int scanCode, int key, int modifiers) const
{
    const auto vk = keyOf(quint32(scanCode), key);
    const auto mods = modifiersOf(Qt::KeyboardModifiers(modifiers));
    for (const auto& s : m_table) if (s.vk == vk && s.modifiers == mods) return int(s.action);
    return -1;
}

bool Shortcuts::caught(const QKeyEvent& e)
{
    if (m_catching < 0) return false;
    if (e.key() == Qt::Key_Escape && e.modifiers() == Qt::NoModifier) {
        stop();
        return true;
    }
    const auto vk = keyOf(e.nativeScanCode(), e.key());
    if (!vk || modifierOf(vk) || isLockKey(vk)) return true; // still on the way to the whole combination
    const auto mods = modifiersOf(e.modifiers());
    // A bare letter would be taken away from the game.
    if (!mods && !(vk >= 0x70 && vk <= 0x87)) return true;
    for (const auto& s : m_table) {
        if (int(s.action) == m_catching || s.vk != vk || s.modifiers != mods) continue;
        emit taken(nameOf(s.action));
        return true;
    }
    QVariantMap kept = m_settings->value("shortcuts").toMap();
    for (auto& s : m_table) {
        if (int(s.action) != m_catching) continue;
        s.modifiers = mods, s.vk = vk;
        kept[QString::number(m_catching)] = QVariantList{mods, vk};
    }
    m_settings->keep("shortcuts", kept);
    apply();
    stop();
    emit changed();
    return true;
}

void Shortcuts::apply() { m_input->setShortcuts(m_table); }

} // namespace kumori
