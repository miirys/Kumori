#include "gfn/Plan.h"

#include "gfn/Nvidia.h"

#include <algorithm>
#include <cmath>

namespace kumori::plan {

using namespace Qt::StringLiterals;

// Text for a switch, and for some of them a list: a feature that names nothing is off.
static bool isOn(const J& feature)
{
    const J value = feature["textValue"];
    if (value.isTrue()) return true;
    const QString text = value.string().trimmed();
    if (text.startsWith(u'[')) return !J::parse(text.toUtf8()).array().isEmpty();
    return text.compare(u"true"_s, Qt::CaseInsensitive) == 0 || text == u"1" || !feature["setValue"].array().isEmpty();
}

Membership parse(const J& j)
{
    Membership m;
    m.tier = nvidia::tierName(j["membershipTier"].string());
    for (const auto& e : j["features"]["resolutions"].array()) {
        const AllowedMode a{int(e["widthInPixels"].integer().value_or(0)), int(e["heightInPixels"].integer().value_or(0)), int(e["framesPerSecond"].integer().value_or(0))};
        if (a.width <= 0 || a.height <= 0 || a.fps <= 0) continue;
        // Some accounts list every mode without flags. Then all of them are allowed.
        if (e["isEntitled"].boolean().value_or(true) && !m.modes.contains(a)) m.modes << a;
    }
    std::ranges::sort(m.modes, [](const AllowedMode& a, const AllowedMode& b) { return std::tie(a.height, a.fps, a.width) > std::tie(b.height, b.fps, b.width); });
    // What isn't mentioned is left to those who pay, and taken as missing for everyone else.
    const bool usual = paid(m.tier);
    m.hdr = m.scaling = m.rays = m.framing = m.finerHud = m.keepsSettings = usual;
    for (const auto& f : j["features"]["features"].array()) {
        const QString key = f["key"].string();
        if (key == u"SUPPORTED_DLSS_FG_MULTIPLIERS") {
            for (const auto& v : f["setValue"].array()) m.frameMultipliers << v.string().toUpper();
            for (const auto& v : J::parse(f["textValue"].string().toUtf8()).array()) if (v["isEntitled"].isTrue()) m.frameMultipliers << v["value"].string().toUpper();
        } else if (key == u"HDR_ENABLED") m.hdr = isOn(f);
        else if (key == u"SUPPORTED_DLSS_OVERRIDE_SR") m.scaling = isOn(f);
        else if (key == u"SUPPORTED_DLSS_OVERRIDE_RR") m.rays = isOn(f);
        else if (key == u"SUPPORTED_DLSS_OVERRIDE_FG") m.framing = isOn(f);
        else if (key == u"HUD_STREAMING") m.finerHud = isOn(f);
        else if (key == u"IN_GAME_SETTINGS_PERSISTENCE_ENABLED") m.keepsSettings = isOn(f);
    }
    m.frameMultipliers.removeDuplicates();
    if (const auto minutes = j["remainingTimeInMinutes"].number()) m.hoursLeft = *minutes / 60;
    // The whole month's, or what it is made of. Without either only the hours left are shown.
    double whole = j["totalTimeInMinutes"].number().value_or(0);
    if (whole <= 0) for (const char* part : {"allottedTimeInMinutes", "purchasedTimeInMinutes", "rolledOverTimeInMinutes"}) whole += j[part].number().value_or(0);
    if (whole > 0) m.hoursTotal = whole / 60;
    m.unlimited = j["subType"].string() == u"UNLIMITED";
    return m;
}

bool paid(const QString& tier) { return !tier.isEmpty() && tier != u"Free"; }

// A plan whose modes were left out is taken by its name.
static QList<AllowedMode> modes(const Membership& m)
{
    if (!m.modes.isEmpty()) return m.modes;
    if (m.tier == u"Ultimate") return {{3840, 2160, 120}, {2560, 1440, 240}, {1920, 1080, 360}};
    if (paid(m.tier)) return {{2560, 1440, 60}};
    return {{Everyone.width, Everyone.height, Everyone.fps}};
}

bool mode(const Known& m, int lines, int fps)
{
    if (!m) return lines <= Everyone.height && fps <= Everyone.fps;
    return std::ranges::any_of(modes(*m), [&](const AllowedMode& a) { return a.height >= lines && a.fps >= fps; });
}

bool hdr(const Known& m) { return m && m->hdr; }
bool scaling(const Known& m) { return m && m->scaling; }
bool rays(const Known& m) { return m && m->rays; }
bool framing(const Known& m) { return m && m->framing; }
bool finerHud(const Known& m) { return m && m->finerHud; }
bool keepsSettings(const Known& m) { return m && m->keepsSettings; }

bool frames(const Known& m, const QString& frames)
{
    if (!frames.startsWith(u'x')) return true;
    if (!framing(m)) return false;
    return m->frameMultipliers.isEmpty() ? paid(m->tier) : m->frameMultipliers.contains(frames.mid(1) + u'X') || m->frameMultipliers.contains(frames.mid(1));
}

Mode fit(const Known& m, const Mode& want)
{
    if (!m) {
        if (want.height <= Everyone.height && want.width <= Everyone.width && want.fps <= Everyone.fps) return want;
        if (want.height >= Everyone.height) return Everyone;
        return {std::min(want.width, Everyone.width), want.height, std::min(want.fps, Everyone.fps)};
    }
    const auto all = modes(*m);
    const auto best = [&](auto shapeFits) -> std::optional<Mode> {
        std::optional<Mode> out;
        for (const auto& a : all) {
            if (!shapeFits(a) || a.height > want.height || a.fps > want.fps) continue;
            if (!out || std::pair(a.height, a.fps) > std::pair(out->height, out->fps)) out = Mode{a.width, a.height, a.fps};
        }
        return out;
    };
    const double shape = double(want.width) / want.height;
    const auto same = [&](const AllowedMode& a) { return std::abs(double(a.width) / a.height - shape) < 0.05; };
    for (const auto& a : all) if (same(a) && a.height >= want.height && a.fps >= want.fps) return want;
    auto got = best(same);
    if (!got || (want.height > 1080 && got->height < 1080)) got = best([](const AllowedMode& a) { return a.width * 9 == a.height * 16; });
    if (got) return *got;
    // Only larger ones are listed, or only other shapes.
    return mode(m, want.height, want.fps) ? want : Mode{want.height > Everyone.height ? Everyone.width : want.width, std::min(want.height, Everyone.height), Everyone.fps};
}

DlssOverrides fit(const Known& m, DlssOverrides d)
{
    if (!scaling(m)) d.srModel = d.srMode = 0;
    if (!rays(m)) d.rrModel = 0;
    if (!framing(m)) d.fgModel = d.fgMultiplier = 0;
    else if (d.fgMultiplier > 2 && !frames(m, u'x' + QString::number(d.fgMultiplier))) d.fgMultiplier = 0;
    return d;
}

QString refused(State state, const QString& tier, bool plain)
{
    switch (state) {
    case State::None: return u"This account has no GeForce NOW membership yet. Join on NVIDIA\u2019s website, where the free plan is enough, and then try again."_s;
    case State::Unknown: return u"GeForce NOW says this isn\u2019t in your membership, and Kumori couldn\u2019t read which one you have. Try again in a moment."_s;
    case State::Known: break;
    }
    const QString yours = tier.isEmpty() ? u"Your membership"_s : u"Your %1 membership"_s.arg(tier);
    if (plain) return yours + u" doesn\u2019t include this game. It was refused at 1080p and 60 fps as well, so changing your stream settings won\u2019t help."_s;
    return yours + u" doesn\u2019t include this game at the picture it was started with."_s;
}

} // namespace kumori::plan
