#include "app/Fixtures.h"

#include "app/AppModel.h"

namespace kumori {

using namespace Qt::StringLiterals;

namespace fixtures {

static Game make(const char* id, const char* title, const char* store, const char* genre, int art, int hoursAgo, const char* summary = "")
{
    Game g;
    g.id = QString::fromLatin1(id);
    g.title = QString::fromUtf8(title);
    g.publisher = u"Fixture Games"_s;
    g.genres = {QString::fromLatin1(genre)};
    g.kinds = {g.genres.first().toUpper().replace(u'-', u'_')};
    g.summary = QString::fromUtf8(summary);
    Variant v;
    v.id = g.id + u"-v"_s;
    v.store = QString::fromLatin1(store);
    v.owned = v.selected = true;
    if (hoursAgo >= 0) v.lastPlayed = QDateTime::currentDateTimeUtc().addSecs(-3600ll * hoursAgo);
    g.variants = {v};
    if (art >= 0) {
        const QString seed = QString::number(art);
        g.hero = g.banner = u"image://art/wide/"_s + seed;
        g.boxArt = u"image://art/tall/"_s + seed;
        g.screenshots = {u"image://art/wide/"_s + QString::number(art + 30), u"image://art/wide/"_s + QString::number(art + 31), u"image://art/wide/"_s + QString::number(art + 32)};
    }
    return g;
}

static QList<Game> plain()
{
    return {
        make("lanternfall", "Lanternfall", "STEAM", "Action", 0, 2, "Carry the last light through a drowned city, one lantern at a time. Every flame you leave behind changes the map."),
        make("tidebreaker", "Tidebreaker", "EPIC", "Racing", 6, 20, "Hydrofoil racing across storm fronts. Read the swell, cut the corner, and hold the line when the wave breaks."),
        make("northwind", "Northwind Rally", "STEAM", "Racing", 1, 30),
        make("ember-garden", "Ember Garden", "UPLAY", "Simulation", 2, 50),
        make("quiet-orbit", "Quiet Orbit", "STEAM", "Puzzle", 3, 70),
        make("hollow-signal", "Hollow Signal", "STEAM", "Horror", 4, 90),
        make("hollow-signal-x", "Hollow Signal", "XBOX", "Horror", 9, -1),
        make("long-title", "The Extraordinarily Long Chronicle of the Lantern Keepers: Definitive Anniversary Edition", "GOG", "Role-playing", 5, 120, "A title long enough to test every line limit in the app."),
        make("paper-moons", "Paper Moons", "EPIC", "Platformer", -1, -1),
        make("saltmarsh", "Saltmarsh", "STEAM", "Strategy", 7, -1, "Bright artwork, to check text and focus over light pictures."),
        make("glass-harbor", "Glass Harbor", "EA_APP", "Adventure", 10, -1),
        make("copperline", "Copperline", "BATTLENET", "Shooter", 11, -1),
        make("wildfrost", "Wildfrost Trail", "STEAM", "Survival", 12, -1),
        make("starling", "Starling Express", "STEAM", "Simulation", 13, -1),
        make("moth-and-key", "Moth & Key", "GOG", "Puzzle", 14, -1),
        make("deep-current", "Deep Current", "XBOX", "Action", 16, -1),
        make("pollen", "Pollen", "EPIC", "Casual", 17, -1),
    };
}

QList<Game> games()
{
    auto out = plain();
    for (auto& g : out) {
        if (g.id == u"tidebreaker" || g.id == u"copperline" || g.id == u"pollen") {
            g.genres << u"Free to Play"_s;
            g.kinds << u"FREE_TO_PLAY"_s;
        }
        g.favorite = g.id == u"quiet-orbit" || g.id == u"saltmarsh" || g.id == u"moth-and-key";
        if (g.id == u"wildfrost") g.variants.first().status = u"PATCHING"_s;
        g.variants.first().url = u"https://store.example/"_s + g.id;
    }
    return out;
}

// As the service words it, with what isn't in the plan listed too.
static const QByteArray freePlan = R"({"membershipTier":"FREE","remainingTimeInMinutes":2460,"totalTimeInMinutes":6000,"features":{
    "resolutions":[{"widthInPixels":3840,"heightInPixels":2160,"framesPerSecond":120,"isEntitled":false},{"widthInPixels":2560,"heightInPixels":1440,"framesPerSecond":60,"isEntitled":false},
                   {"widthInPixels":1920,"heightInPixels":1080,"framesPerSecond":60,"isEntitled":true},{"widthInPixels":1280,"heightInPixels":720,"framesPerSecond":60,"isEntitled":true}],
    "features":[{"key":"HDR_ENABLED","textValue":"false"}]}})";

static QList<Game> pick(std::initializer_list<const char*> ids)
{
    QList<Game> out;
    const auto all = games();
    for (const char* id : ids) for (const auto& g : all) if (g.id == QLatin1String(id)) out << g;
    return out;
}

QList<Shelf> shelves()
{
    return {
        {u"new"_s, u"New on GeForce NOW"_s, pick({"saltmarsh", "glass-harbor", "copperline", "wildfrost", "starling", "paper-moons", "deep-current", "pollen"})},
        {u"indie"_s, u"Small and brilliant"_s, pick({"moth-and-key", "pollen", "hollow-signal-x", "quiet-orbit", "ember-garden"})},
    };
}

// As much as a player of many years has: a library of hundreds and Home many screens long.
static QList<Game> manyGames()
{
    auto out = games();
    for (int i = int(out.size()); i < 240; ++i) {
        Game g = make("", "", i % 3 ? "STEAM" : "EPIC", i % 2 ? "Action" : "Strategy", i + 40, i < 40 ? 100 + i : -1, "One of many, to see how a long library behaves.");
        g.id = u"many-%1"_s.arg(i);
        g.title = u"Harbour %1"_s.arg(i);
        g.variants.first().id = g.id + u"-v"_s;
        out << g;
    }
    return out;
}

static QList<Shelf> manyShelves()
{
    auto out = shelves();
    const auto all = manyGames();
    for (int i = 0; i < 14; ++i) out << Shelf{u"many%1"_s.arg(i), u"Shelf %1"_s.arg(i + 1), all.mid(17 + i * 14, 24)};
    return out;
}

static QList<stores::Link> links(bool connected, bool troubled)
{
    using L = stores::Link;
    const auto now = QDateTime::currentDateTimeUtc();
    QList<L> out;
    for (const char* code : {"STEAM", "EPIC", "UPLAY", "XBOX", "BATTLENET", "GOG", "GAIJIN"}) {
        L l;
        l.code = QString::fromLatin1(code);
        l.name = stores::label(l.code);
        l.links = l.code != u"STEAM";
        l.syncs = l.code != u"EPIC";
        out << l;
    }
    if (!connected) return out;
    const auto on = [&](int i, const QString& account, int games, int hours) {
        out[i].state = L::State::Connected;
        out[i].account = account;
        out[i].games = games;
        out[i].sync = L::Sync::Done;
        out[i].synced = now.addSecs(-3600ll * hours);
    };
    on(0, u"skytester"_s, 8, 1);
    on(1, u"Sky Tester"_s, 3, 30);
    out[1].synced = {};
    on(2, u"SkyT"_s, 1, 90);
    if (!troubled) return out;
    out[2].state = L::State::Expired;
    on(3, u"SkyTester"_s, 0, 900);
    out[3].sync = L::Sync::Private;
    return out;
}

QList<PlayedSession> sessions()
{
    QList<PlayedSession> out;
    const auto all = games();
    for (int i = 0; i < 26; ++i) {
        const auto& g = all[i / 3 % 5];
        PlayedSession s;
        s.title = g.title;
        s.start = u"fixture-%1"_s.arg(i);
        s.seconds = 1500 + i * 5 % 9 * 900;
        s.startDate = QDateTime::currentDateTimeUtc().addSecs(-(i + 1) * 16000ll - std::max(0, i - 4) * 20000ll); // some ten days
        out << s;
    }
    return out;
}

} // namespace fixtures

void AppModel::useFixtures(const QString& state)
{
    m_fixtures = true;
    m_starting = state == u"splash";
    if (state == u"signin") {
        m_starting = false;
        m_challenge.userCode = u"KMRI-2026"_s;
        m_challenge.uri = u"https://www.nvidia.com/activate"_s;
        m_challenge.uriComplete = u"https://www.nvidia.com/activate?user_code=KMRI-2026"_s;
    } else {
        m_signedIn = true;
        m_profile = {u"fixture"_s, u"Sky Tester"_s, u"player@example.com"_s, false};
    }
    if (state == u"problem") m_problem = u"The connection timed out. Check your network and try again."_s;
    if (state != u"problem" && state != u"signin" && state != u"splash" && state != u"loading") {
        m_loaded = true;
        if (state == u"free") setPlan(plan::State::Known, plan::parse(J::parse(fixtures::freePlan)));
        else if (state == u"noplan") setPlan(plan::State::None, {});
        else if (state == u"unknownplan") setPlan(plan::State::Unknown, {}, true);
        else {
            Membership m;
            m.tier = u"Ultimate"_s;
            m.hoursLeft = 86;
            m.hoursTotal = 115;
            m.hdr = m.scaling = m.rays = m.framing = m.finerHud = m.keepsSettings = true;
            setPlan(plan::State::Known, m);
        }
        m_regions = {{u"EU Central"_s, u"https://eu-central.example"_s}, {u"EU West"_s, u"https://eu-west.example"_s}, {u"US East"_s, u"https://us-east.example"_s}, {u"US West"_s, u"https://us-west.example"_s}};
        if (state != u"empty") {
            const bool many = state == u"many";
            m_shelves = many ? fixtures::manyShelves() : fixtures::shelves();
            if (state == u"running") m_sessions = m_listed = {{u"s1"_s, u"tidebreaker-v"_s, 3, {}, {}}, {u"s2"_s, u"quiet-orbit-v"_s, 3, {}, {}}};
            // An account that has never played anything, and one with a game NVIDIA doesn't list.
            if (state == u"elsewhere") m_sessions = m_listed = {{u"s1"_s, u"unlisted"_s, 3, {}, {}}};
            const bool fresh = state == u"nohistory";
            auto games = many ? fixtures::manyGames() : fixtures::games();
            if (fresh) for (auto& g : games) g.variants.first().lastPlayed = {};
            setLibrary(games);
            if (!fresh) {
                auto played = fixtures::sessions();
                if (many || state == u"missing") for (auto& s : played) s.own = true;
                m_history = PlayHistory::of(played);
            }
            // Nothing in the library, or in the catalogue, is all of this.
            if (state == u"nomatch") {
                const GameFilter f{.free = true, .stores = {u"GOG"_s}};
                m_libraryFilters.set(f);
                m_searchFilters.set(f);
            }
        }
        // "stores" has one of each kind, "nostores" has none connected.
        m_stores->showFixture(u"ready"_s, fixtures::links(state != u"nostores" && state != u"empty", state == u"stores"));
        m_historyChecked = true;
        m_accountHistory = state == u"many" ? u"sign-in"_s : state == u"expired" || state == u"missing" ? state : u"ok"_s;
    }
    arrange();
    emit startingChanged();
    emit signedInChanged();
    emit loadedChanged();
    emit accountChanged();
    emit challengeChanged();
    emit problemChanged();
    emit regionsChanged();
    emit sessionsChanged();
    emit historyChanged();
}

} // namespace kumori
