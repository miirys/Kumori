#include "input/KeyboardLayout.h"

#include "input/WindowInput.h"

#include <QGuiApplication>
#include <QHash>
#include <QLoggingCategory>

#include <xkbcommon/xkbregistry.h>

#include <algorithm>
#include <memory>

namespace kumori {

Q_LOGGING_CATEGORY(lcLayout, "kumori.input.layout")

namespace {

struct Entry {
    std::string_view layout;
    std::string_view variant; // how the variant's name starts, or empty for all others
    std::string_view tag;
};

// XKB's layouts to the ones GeForce NOW knows. A variant stands before the layout's own row.
// Layouts that are a US keyboard with another name are left out, because en-US is the answer for
// everything that is not here.
constexpr Entry kLayouts[] = {
    {"af", "ps", "ps-AF"},
    {"af", "uz", "uz-Cyrl-UZ"},
    {"af", "", "fa-IR"},
    {"al", "", "sq-AL"},
    {"am", "", "hy-AM"},
    {"ara", "", "ar-SA"},
    {"at", "", "de-DE"},
    {"az", "cyrillic", "az-Cyrl-AZ"},
    {"az", "", "az-Latn-AZ"},
    {"ba", "", "hr-BA"},
    {"bd", "", "bn-IN"},
    {"be", "", "fr-BE"},
    {"bg", "", "bg-BG"},
    {"br", "", "pt-BR"},
    {"bt", "", "dz-BT"},
    {"bw", "", "tn-ZA"},
    {"by", "", "be-BY"},
    {"ca", "eng", "en-CA"},
    {"ca", "ike", "iu-Cans-CA"},
    {"ca", "", "fr-CA"},
    {"cd", "", "fr-FR"},
    {"ch", "fr", "fr-CH"},
    {"ch", "", "de-CH"},
    {"cm", "azerty", "fr-FR"},
    {"cm", "french", "fr-FR"},
    {"cn", "mon", "mn-Mong-CN"},
    {"cn", "tib", "bo-CN"},
    {"cn", "ug", "ug-CN"},
    {"cn", "", "zh-CN"},
    {"cz", "", "cs-CZ"},
    {"de", "dsb", "hsb-DE"},
    {"de", "ru", "ru-RU"},
    {"de", "", "de-DE"},
    {"dk", "", "da-DK"},
    {"dz", "ar", "ar-SA"},
    {"dz", "azerty", "fr-FR"},
    {"dz", "ber", "tzm-Latn-DZ"},
    {"dz", "qwerty-gb", "en-GB"},
    {"dz", "qwerty-us", "en-US"},
    {"dz", "", "tzm-Latn-DZ"},
    {"ee", "", "et-EE"},
    {"eg", "", "ar-SA"},
    {"es", "", "es-ES_tradnl"},
    {"fi", "smi", "se-SE"},
    {"fi", "", "fi-FI"},
    {"fo", "", "fo-FO"},
    {"fr", "geo", "ka-GE"},
    {"fr", "", "fr-FR"},
    {"gb", "", "en-GB"},
    {"ge", "os", "ka-GE"},
    {"ge", "ru", "ru-RU"},
    {"ge", "", "ka-GE"},
    {"gr", "", "el-GR"},
    {"hr", "", "hr-HR"},
    {"hu", "", "hu-HU"},
    {"ie", "", "en-IE"},
    {"il", "", "he-IL"},
    {"in", "asm", "as-IN"},
    {"in", "ben", "bn-IN"},
    {"in", "eng", "en-IN"},
    {"in", "guj", "gu-IN"},
    {"in", "guru", "pa-IN"},
    {"in", "jhelum", "pa-IN"},
    {"in", "kan", "kn-IN"},
    {"in", "mal", "ml-IN"},
    {"in", "mar", "mr-IN"},
    {"in", "ori", "or-IN"},
    {"in", "tam", "ta-IN"},
    {"in", "tel", "te-IN"},
    {"in", "urd", "ur-PK"},
    {"in", "", "hi-IN"},
    {"iq", "", "ar-SA"},
    {"ir", "", "fa-IR"},
    {"is", "", "is-IS"},
    {"it", "geo", "ka-GE"},
    {"it", "", "it-IT"},
    {"jp", "", "ja-106"},
    {"kg", "", "ky-KG"},
    {"kh", "", "km-KH"},
    {"kr", "", "ko-KR"},
    {"kz", "ruskaz", "ru-RU"},
    {"kz", "", "kk-KZ"},
    {"la", "", "lo-LA"},
    {"latam", "", "es-MX"},
    {"lk", "tam", "ta-IN"},
    {"lk", "", "si-LK"},
    {"lt", "", "lt-LT"},
    {"lv", "", "lv-LV"},
    {"ma", "french", "fr-FR"},
    {"ma", "", "ar-SA"},
    {"me", "cyrillic", "sr-Cyrl-CS"},
    {"me", "", "sr-Latn-CS"},
    {"mk", "", "mk-MK"},
    {"ml", "fr", "fr-FR"},
    {"mn", "", "mn-MN"},
    {"mt", "alt-gb", "en-GB"},
    {"mt", "", "mt-MT"},
    {"mv", "", "dv-MV"},
    {"ng", "hausa", "ha-Latn-NG"},
    {"ng", "igbo", "ig-NG"},
    {"ng", "yoruba", "yo-NG"},
    {"nl", "", "nl-NL"},
    {"no", "smi", "se-NO"},
    {"no", "", "nb-NO"},
    {"np", "", "ne-NP"},
    {"nz", "mao", "mi-NZ"},
    {"pk", "ara", "ar-SA"},
    {"pk", "", "ur-PK"},
    {"pl", "ru", "ru-RU"},
    {"pl", "", "pl-PL"},
    {"pt", "", "pt-PT"},
    {"ro", "", "ro-RO"},
    {"rs", "latin", "sr-Latn-CS"},
    {"rs", "", "sr-Cyrl-CS"},
    {"ru", "bak", "ba-RU"},
    {"ru", "sah", "sah-RU"},
    {"ru", "srp", "sr-Cyrl-CS"},
    {"ru", "tt", "tt-RU"},
    {"ru", "", "ru-RU"},
    {"se", "rus", "ru-RU"},
    {"se", "smi", "se-SE"},
    {"se", "", "sv-SE"},
    {"si", "", "sl-SI"},
    {"sk", "", "sk-SK"},
    {"sn", "", "wo-SN"},
    {"sy", "syc", "syr-SY"},
    {"sy", "", "ar-SA"},
    {"tg", "", "fr-FR"},
    {"th", "", "th-TH"},
    {"tj", "", "tg-Cyrl-TJ"},
    {"tm", "", "tk-TM"},
    {"tr", "", "tr-TR"},
    {"tw", "", "zh-TW"},
    {"ua", "", "uk-UA"},
    {"us", "chr", "chr-Cher-US"},
    {"us", "haw", "haw-US"},
    {"us", "rus", "ru-RU"},
    {"uz", "latin", "en-US"},
    {"uz", "", "uz-Cyrl-UZ"},
    {"vn", "fr", "fr-FR"},
    {"vn", "", "vi-VN"},
};

// Every layout this system has, by the full name keymaps carry.
const QHash<QString, QString>& tagsByName()
{
    static const QHash<QString, QString> table = [] {
        QHash<QString, QString> tags;
        const std::unique_ptr<rxkb_context, decltype(&rxkb_context_unref)> context(
            rxkb_context_new(RXKB_CONTEXT_LOAD_EXOTIC_RULES), rxkb_context_unref);
        if (!context || !rxkb_context_parse_default_ruleset(context.get())) {
            qCWarning(lcLayout) << "the system's list of keyboard layouts cannot be read";
            return tags;
        }
        for (auto* l = rxkb_layout_first(context.get()); l; l = rxkb_layout_next(l)) {
            const char* variant = rxkb_layout_get_variant(l);
            const auto tag = gfnKeyboardLayout(rxkb_layout_get_name(l), variant ? variant : "");
            tags.insert(QString::fromUtf8(rxkb_layout_get_description(l)),
                        QString::fromLatin1(tag.data(), qsizetype(tag.size())));
        }
        return tags;
    }();
    return table;
}

} // namespace

std::string_view gfnKeyboardLayout(std::string_view layout, std::string_view variant)
{
    // These are a US keyboard with the country's letters on AltGr.
    if (variant == "us" || variant.starts_with("us-"))
        return "en-US";
    const auto hit = std::ranges::find_if(
        kLayouts, [&](const Entry& e) { return e.layout == layout && variant.starts_with(e.variant); });
    return hit == std::end(kLayouts) ? "en-US" : hit->tag;
}

QString gfnKeyboardLayout(const QString& xkbName) { return tagsByName().value(xkbName, QStringLiteral("en-US")); }

QString keyboardLayout()
{
    QString name;
    if (auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
        name = waylandLayoutName(wayland->display());
    else if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
        name = x11LayoutName(x11->display());
    const QString tag = gfnKeyboardLayout(name);
    qCInfo(lcLayout) << "keyboard layout" << name << "is" << tag;
    return tag;
}

} // namespace kumori
