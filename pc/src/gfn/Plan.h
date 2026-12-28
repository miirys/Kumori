#pragma once

#include "gfn/Launch.h"
#include "gfn/Models.h"

#include <optional>

// What the account's plan lets Kumori ask for. No network and no interface here, so all of it is
// covered by tests.
namespace kumori::plan {

enum class State {
    Unknown, // not read yet, or it couldn't be
    None,    // NVIDIA has no membership for this account, not even the free one
    Known,
};

using Known = std::optional<Membership>; // none while the state is another

// Until the plan is known, only what every plan has.
inline constexpr Mode Everyone{1920, 1080, 60};

Membership parse(const J& j);
// One of those that are paid for. A plan of a name that isn't known yet counts as one.
bool paid(const QString& tier);

bool mode(const Known& m, int lines, int fps);
bool hdr(const Known& m);
bool frames(const Known& m, const QString& frames); // by the setting's name, such as "x4"
bool scaling(const Known& m);  // DLSS super resolution, and the next two
bool rays(const Known& m);
bool framing(const Known& m);
bool finerHud(const Known& m);
bool keepsSettings(const Known& m);

// The closest the plan has to what is wanted, in the same shape where it can be.
Mode fit(const Known& m, const Mode& want);
DlssOverrides fit(const Known& m, DlssOverrides want);

// The service said that the account isn't entitled. Whether it is about the game or about how it
// was asked for shows in what else was tried: `plain` is 1080p at 60 fps with nothing on top.
inline bool refusal(int statusCode) { return statusCode == 18 || statusCode == 68; }
QString refused(State state, const QString& tier, bool plain);

} // namespace kumori::plan
