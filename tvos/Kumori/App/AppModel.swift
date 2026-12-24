import Combine
import Foundation
import SwiftUI

/// The account and its games: sign-in, membership, library and running sessions.
@MainActor
final class AppModel: ObservableObject {
    @Published private(set) var signedIn = false
    @Published private(set) var loading = true
    @Published private(set) var profile: Profile?
    @Published private(set) var membership: Membership?
    /// When `membership` was fetched, so the time left can be counted down from it.
    @Published private(set) var membershipAt: Date?
    /// Every GeForce NOW session on the account, across every device, newest first. Kept on
    /// this Apple TV, so it grows past what the service returns.
    @Published private(set) var playSessions: [PlayedSession] = [] {
        didSet {
            guard playSessions.isEmpty else { return }
            playtime = [:]
            playedAt = [:]
            gameTotals = []
        }
    }
    /// Seconds played per game, keyed by `Playtime.key(title)`.
    private(set) var playtime: [String: Int] = [:]
    /// When each game was last played, keyed by `Playtime.key(title)`.
    private(set) var playedAt: [String: Date] = [:]
    /// The games in the play history by hours, most first.
    private(set) var gameTotals: [Playtime.GameTotal] = []
    /// The play history has been asked for at least once since launch.
    @Published private(set) var playHistoryChecked = false

    private func take(_ kept: Playtime.Kept) {
        if playSessions != kept.sessions { playSessions = kept.sessions }
        playtime = kept.seconds
        playedAt = kept.last
        gameTotals = kept.games
    }
    @Published private(set) var library: [Game] = [] {
        didSet {
            libraryAToZ = library.sorted { $0.title.localizedStandardCompare($1.title) == .orderedAscending }
            recent = library.filter { $0.lastPlayed != nil }
                .sorted { ($0.lastPlayed ?? .distantPast) > ($1.lastPlayed ?? .distantPast) }
            featuredGame = Self.featured(library, records: StreamHistory.shared.records)
            byTitle = nil
        }
    }
    /// The library A to Z, sorted once when it changes. Library sorted it on every redraw,
    /// and it redraws whenever anything here changes (a session poll, the play history).
    private(set) var libraryAToZ: [Game] = []
    /// Games played most recently first, for the top of Home.
    private(set) var recent: [Game] = []
    /// The game at the top of Home when nothing is running (`featured`).
    private(set) var featuredGame: Game?
    @Published private(set) var shelves: [Shelf] = [] {
        didSet { byTitle = nil }
    }
    /// Every game known, by `Playtime.key(title)`. Made when first asked for.
    private var byTitle: [String: Game]?
    @Published private(set) var sessions: [ActiveSession] = []
    @Published private(set) var regions: [Region] = []
    @Published private(set) var problem: String?
    /// True once a load has come back, so an empty Home or Library can say "nothing here"
    /// instead of showing a spinner forever.
    @Published private(set) var loaded = false

    // Sign-in screen.
    @Published private(set) var challenge: DeviceChallenge?
    @Published private(set) var signInNote: String?

    private(set) var streamingBase = Nvidia.defaultStreaming
    private(set) var vpcId: String?
    private var tokens: Tokens?
    private var renewing: Task<Tokens, Error>?
    private var loginTask: Task<Void, Never>?
    /// Goes up at every sign-out. Work that started before then checks it and lets go of
    /// its answer, so a load or renewal still in flight can't bring the old account back.
    private var epoch = 0
    private var clientCheckedAt = Date.distantPast
    /// The load that is running, so asking again (Try Again, pressed twice) waits for it
    /// instead of starting another beside it.
    private var loadRunning: (epoch: Int, task: Task<Void, Never>)?
    private var historyWatch: AnyCancellable?
    #if DEBUG
    /// Set by the fixture harness: no network, no keychain, answers come from fixtures.
    private(set) var fixtureMode = false
    private(set) var fixtureSearchFails = false
    #endif

    let deviceId: String = {
        if let id = UserDefaults.standard.string(forKey: "deviceId") { return id }
        let id = UUID().uuidString.lowercased()
        UserDefaults.standard.set(id, forKey: "deviceId")
        return id
    }()

    init() {
        // The play history kept from last time, read off the main thread: it can hold
        // thousands of sessions, and this runs before the first frame.
        let mine = epoch
        Task { [weak self] in
            let kept = await Task.detached(priority: .userInitiated) { Playtime.Kept(Playtime.remembered()) }.value
            guard let self, mine == self.epoch, self.playSessions.isEmpty, !kept.sessions.isEmpty else { return }
            self.take(kept)
        }
        // A finished stream can change which game was streamed the most.
        historyWatch = StreamHistory.shared.$records.dropFirst().sink { [weak self] records in
            guard let self else { return }
            let now = Self.featured(self.library, records: records)
            guard now != self.featuredGame else { return }
            self.objectWillChange.send()
            self.featuredGame = now
        }
    }

    /// The game at the top of Home when nothing is running: her own games only, never the
    /// catalogue's promotions. The one streamed the most on this Apple TV, then the last
    /// played, then the first in the library.
    static func featured(_ library: [Game], records: [StreamRecord]) -> Game? {
        var seconds: [String: Int] = [:]
        for r in records {
            if let id = r.gameId { seconds[id, default: 0] += r.seconds }
        }
        if !seconds.isEmpty {
            func total(_ g: Game) -> Int { ([g.id] + g.variants.map(\.id)).reduce(0) { $0 + (seconds[$1] ?? 0) } }
            let played = library.map { ($0, total($0)) }.filter { $0.1 > 0 }
            if let top = played.max(by: { $0.1 < $1.1 }) { return top.0 }
        }
        return library.filter { $0.lastPlayed != nil }.max { ($0.lastPlayed ?? .distantPast) < ($1.lastPlayed ?? .distantPast) }
            ?? library.first
    }

    func start() async {
        if let d = Keychain.load(), let t = try? JSONDecoder().decode(Tokens.self, from: d) {
            tokens = t
            profile = Nvidia.profile(from: t.id ?? t.access)
            signedIn = true
            await load()
        }
        loading = false
    }

    /// A token the services accept, renewed first when it is about to run out, or when
    /// `force` says a service has just refused it.
    ///
    /// Only a refused renewal ends the sign-in. A network failure or a busy server never does.
    func serviceToken(force: Bool = false) async throws -> String {
        guard var t = tokens else { throw APIError(message: "Sign in first.", code: 401) }
        let mine = epoch
        // The client token is what keeps the sign-in alive, and it runs out too. Fetch a
        // fresh one at every start and a few times a day while the access token still works.
        let recheck: TimeInterval = (t.client ?? "").isEmpty ? 300 : 6 * 3600
        if t.staleAt > Date().addingTimeInterval(60), Date().timeIntervalSince(clientCheckedAt) > recheck {
            clientCheckedAt = Date()
            if let fresh = try? await Nvidia.withClientToken(t) {
                guard mine == epoch else { throw CancellationError() }
                store(fresh)
                t = fresh
            }
        }
        let expired = t.staleAt <= Date()
        if !force && t.staleAt > Date().addingTimeInterval(300) { return t.service }
        let over = APIError(message: "Your sign-in has expired.", code: 401)
        guard t.canRenew else {
            // Nothing to renew with. While the token still works, use it; after that the
            // only way forward is to sign in again.
            if !expired && !force { return t.service }
            signOut(note: "Your sign-in has expired. Sign in again to continue.")
            throw over
        }
        if let renewing { return try await renewing.value.service }
        let userId = profile?.userId
        let task = Task { try await Nvidia.renew(t, userId: userId) }
        renewing = task
        defer { if mine == epoch { renewing = nil } }
        do {
            let fresh = try await task.value
            guard mine == epoch else { throw CancellationError() }
            store(fresh)
            clientCheckedAt = Date()
            if let full = try? await Nvidia.withClientToken(fresh), mine == epoch {
                store(full)
                return full.service
            }
            return fresh.service
        } catch let e as APIError where (400...403).contains(e.code) {
            guard mine == epoch else { throw CancellationError() }
            // NVIDIA said no. If the token had not run out yet, keep using it for now.
            if !expired && !force { return t.service }
            signOut(note: "Your sign-in has expired. Sign in again to continue.")
            throw over
        } catch {
            // Offline, or NVIDIA is having trouble (a 5xx or 429): the saved tokens may still work.
            if error is CancellationError || expired || force { throw error }
            return t.service
        }
    }

    private func store(_ t: Tokens) {
        tokens = t
        Keychain.save(try? JSONEncoder().encode(t))
        if let p = Nvidia.profile(from: t.id ?? t.access) { profile = p }
    }

    // MARK: Sign-in

    /// Shows a code to enter on a phone or computer and waits for it to be used.
    func beginSignIn() {
        #if DEBUG
        if fixtureMode { return }
        #endif
        loginTask?.cancel()
        loginTask = Task {
            // A note that explains the code on screen (why the sign-in ended, or that the
            // last code was declined) stays up with the next code. A network note doesn't.
            var keepNote = signInNote != nil && signInNote != Self.offlineNote
            while !Task.isCancelled && !signedIn {
                do {
                    let provider = try await Nvidia.defaultProvider()
                    streamingBase = provider.streamingUrl
                    let c = try await Nvidia.startDeviceLogin(provider, deviceId: deviceId)
                    challenge = c
                    if !keepNote { signInNote = nil }
                    keepNote = false
                    var wait = c.interval
                    var blips = 0
                    waiting: while !Task.isCancelled && Date() < c.expiresAt {
                        try await Task.sleep(nanoseconds: UInt64(wait) * 1_000_000_000)
                        let answer: Poll
                        do {
                            answer = try await Nvidia.pollDeviceLogin(c)
                            blips = 0
                        } catch {
                            // One dropped request must not replace the code: the person may
                            // be typing it right now. Keep asking for about a minute.
                            if Task.isCancelled || error is CancellationError { return }
                            blips += 1
                            if blips > 12 { throw error }
                            continue waiting
                        }
                        switch answer {
                        case .pending: continue
                        case .slowDown: wait += 5
                        case .expired: break waiting
                        case .denied:
                            signInNote = "The sign-in was declined. Here is a new code."
                            keepNote = true
                            break waiting
                        case .done(let t):
                            let full = (try? await Nvidia.withClientToken(t)) ?? t
                            // try? above swallows a cancellation. A sign-in that was cancelled
                            // or replaced meanwhile (signed out, or a new code asked for)
                            // must not save its account.
                            if Task.isCancelled { return }
                            store(full)
                            // The same way in as a cold start: the wordmark while the library
                            // loads, then Home with its games, so Play has focus from the
                            // first frame instead of the tab bar (K-51).
                            loading = true
                            challenge = nil
                            signInNote = nil
                            signedIn = true
                            await load()
                            loading = false
                            return
                        }
                    }
                } catch is CancellationError {
                    return
                } catch {
                    if Task.isCancelled { return }
                    signInNote = Self.offlineNote
                    keepNote = false
                    // A code that has run out can't be used, so don't leave it up.
                    if let c = challenge, c.expiresAt <= Date() { challenge = nil }
                    try? await Task.sleep(nanoseconds: 4_000_000_000)
                }
            }
        }
    }

    private static let offlineNote = "Couldn\u{2019}t reach NVIDIA. Trying again."

    /// `note` says why, when it wasn't the person's own choice. It shows on the sign-in screen.
    func signOut(note: String? = nil) {
        loginTask?.cancel()
        epoch += 1
        renewing?.cancel()
        renewing = nil
        clientCheckedAt = .distantPast
        signInNote = note
        problem = nil
        vpcId = nil
        tokens = nil
        Keychain.save(nil)
        signedIn = false
        profile = nil
        membership = nil
        membershipAt = nil
        library = []
        shelves = []
        sessions = []
        regions = []
        listed = []
        ending = []
        challenge = nil
        loaded = false
    }

    // MARK: Loading

    func load() async {
        #if DEBUG
        if fixtureMode { return }
        #endif
        // The same account's load: one from before a sign-out isn't this one.
        if let running = loadRunning, running.epoch == epoch { return await running.task.value }
        let mine = epoch
        let task = Task { await reload(epoch: mine) }
        loadRunning = (mine, task)
        await task.value
        if loadRunning?.task == task { loadRunning = nil }
    }

    private func reload(epoch mine: Int) async {
        guard mine == epoch else { return }
        if problem != nil { problem = nil }
        do {
            // Side by side: neither needs the other's answer.
            async let provider = try? await Nvidia.defaultProvider()
            let token = try await serviceToken()
            if let p = await provider, mine == epoch { streamingBase = p.streamingUrl }
            do {
                try await loadAll(token: token, epoch: mine)
                if mine == epoch { loaded = true }
            } catch let e as APIError where e.code == 401 || e.code == 403 {
                // A service turned the token down before its time. Renew it and try once more.
                guard mine == epoch, signedIn else { return }
                try await loadAll(token: try await serviceToken(force: true), epoch: mine)
                if mine == epoch { loaded = true }
            }
        } catch {
            if error is CancellationError || (error as? URLError)?.code == .cancelled { return }
            if signedIn && mine == epoch { problem = error.localizedDescription }
        }
    }

    private func loadAll(token: String, epoch mine: Int) async throws {
        let info = try await Nvidia.serverInfo(streamingBase: streamingBase, token: token)
        guard mine == epoch else { return }
        vpcId = info.vpcId
        if regions != info.regions { regions = info.regions }
        let user = profile?.userId
        // All at once. One after another, each added its own wait to the splash screen.
        async let lib = Nvidia.library(token: token, vpcId: info.vpcId)
        async let rails = try? await Nvidia.shelves(token: token, vpcId: info.vpcId)
        async let plan = Self.membership(token: token, userId: user, vpcId: info.vpcId)
        async let running: Void = refreshSessions()
        let games = try await lib
        let railsNow = await rails
        guard mine == epoch else { return }
        // Only what changed: every screen of games watches this model. What couldn't be
        // fetched this time stays as it was, rather than emptying the screen.
        if library != games { library = games }
        if let railsNow, shelves != railsNow { shelves = railsNow }
        // The cards' pictures, before anyone scrolls to them. The ones Home opens on are
        // made ready to draw; the rest only go to the disk, since a screen of them decoded is
        // tens of megabytes and most are never looked at.
        let onScreen: [Game] = Array(recent.prefix(8)) + Array((shelves.first?.games ?? []).prefix(8))
        let opening: [URL] = onScreen.compactMap { $0.tvPoster.remoteURL }
        TVImageCache.shared.prefetch(opening)
        let further: [Game] = shelves.flatMap { Array($0.games.prefix(10)) } + Array(games.prefix(40))
        var later: [URL] = []
        for g in further {
            later += [g.tvPoster.remoteURL, g.tvHeroCard.remoteURL].compactMap { $0 }
        }
        var seen = Set(opening)
        TVImageCache.shared.warm(later.filter { seen.insert($0).inserted })
        let m = await plan
        await running
        guard mine == epoch else { return }
        if let m {
            if membership != m { membership = m }
            membershipAt = Date()
        }
        if user == nil { Playtime.note("not asked: no user id in the sign-in") }
        if user != nil {
            if tokens?.access == nil { Playtime.note("not asked: no access token") }
            if let access = tokens?.access {
                Playtime.note("asking: \(m == nil ? "membership unknown" : (m?.unlimited == true ? "unlimited" : "time capped"))")
                let unlimited = m?.unlimited ?? false
                Task { [weak self] in
                    let list = (try? await Playtime.sessions(token: token, access: access, unlimited: unlimited)) ?? []
                    Playtime.note("done: \(list.count) sessions")
                    guard let self, mine == self.epoch else { return }
                    if !list.isEmpty {
                        let kept = await Task.detached(priority: .utility) { Playtime.Kept(Playtime.remember(list)) }.value
                        guard mine == self.epoch else {
                            // Signed out while it was being saved: it isn't the next account's.
                            UserDefaults.standard.removeObject(forKey: Playtime.storeKey)
                            return
                        }
                        self.take(kept)
                    }
                    self.playHistoryChecked = true
                }
            }
        }
    }

    private nonisolated static func membership(token: String, userId: String?, vpcId: String?) async -> Membership? {
        guard let userId else { return nil }
        return try? await Nvidia.membership(token: token, userId: userId, vpcId: vpcId)
    }

    /// Seconds played on GeForce NOW across every device, when the account's history has it.
    func secondsPlayed(_ g: Game) -> Int? {
        playtime[Playtime.key(g.title)]
    }

    /// The game a session in the play history was of, going by its title.
    func game(titled title: String) -> Game? {
        if byTitle == nil {
            byTitle = Dictionary((library + shelves.flatMap(\.games)).map { (Playtime.key($0.title), $0) },
                                 uniquingKeysWith: { first, _ in first })
        }
        return byTitle?[Playtime.key(title)]
    }

    /// The last time a game was played on GeForce NOW, from the library or the play history.
    func lastPlayed(_ g: Game) -> Date? {
        [g.lastPlayed, playedAt[Playtime.key(g.title)]].compactMap { $0 }.max()
    }

    /// Asks NVIDIA again how much play time is left. Called when a stream starts, so the
    /// in-game menu counts down from a fresh number.
    func refreshMembership() async {
        #if DEBUG
        if fixtureMode { return }
        #endif
        let mine = epoch
        guard let id = profile?.userId, let token = try? await serviceToken() else { return }
        guard let m = try? await Nvidia.membership(token: token, userId: id, vpcId: vpcId), mine == epoch else { return }
        membership = m
        membershipAt = Date()
    }

    func refreshSessions() async {
        let mine = epoch
        guard let token = try? await serviceToken() else { return }
        if let list = try? await Nvidia.activeSessions(streamingBase: streamingBase, token: token, deviceId: deviceId), mine == epoch {
            listed = list
            // Only when it changed: every screen of games watches this model, and a list
            // handed over unchanged redrew every tile on screen each time it was asked for.
            let now = list.filter { !ending.contains($0.sessionId) }
            if now != sessions { sessions = now }
        }
    }

    /// Sessions being ended right now. They are left off `sessions` at once, so the resume
    /// tile goes away the moment End is pressed instead of after the server catches up.
    private var ending: Set<String> = []
    /// The last list the server gave, sessions being ended included.
    private var listed: [ActiveSession] = []

    /// A session is being ended right now.
    var isEnding: Bool { !ending.isEmpty }

    func hideWhileEnding(_ id: String) {
        ending.insert(id)
        sessions.removeAll { $0.sessionId == id }
    }

    /// The end is over, one way or the other. If the server still lists it, it shows again.
    func doneEnding(_ id: String) {
        ending.remove(id)
        sessions = listed.filter { !ending.contains($0.sessionId) }
    }

    /// The session as the server last listed it, even while it is being ended.
    func listedSession(_ id: String) -> ActiveSession? { listed.first { $0.sessionId == id } }

    /// Games that match, or nil when the search itself failed or was overtaken by a newer one.
    func search(_ text: String) async -> [Game]? {
        #if DEBUG
        if fixtureMode {
            if fixtureSearchFails { return nil }
            return library.filter { $0.title.localizedCaseInsensitiveContains(text) }
        }
        #endif
        guard let vpcId, let token = try? await serviceToken() else { return nil }
        return try? await Nvidia.search(token: token, vpcId: vpcId, text: text)
    }

    /// The game a running session belongs to, when it is one we know.
    func game(for s: ActiveSession) -> Game? {
        (library + shelves.flatMap(\.games)).first { g in g.id == s.appId || g.variants.contains { $0.id == s.appId } }
    }

    func session(for g: Game) -> ActiveSession? {
        sessions.first { s in g.id == s.appId || g.variants.contains { $0.id == s.appId } }
    }
}

#if DEBUG
/// Seeds the real model for the fixture harness, so the real screens can be photographed
/// on the Simulator without an account or a network.
extension AppModel {
    struct FixtureState {
        var signedIn = true
        var loading = false
        var loaded = true
        var profile: Profile?
        var membership: Membership?
        var library: [Game] = []
        var shelves: [Shelf] = []
        var sessions: [ActiveSession] = []
        var regions: [Region] = []
        var problem: String?
        var challenge: DeviceChallenge?
        var signInNote: String?
        var searchFails = false
    }

    func applyFixture(_ s: FixtureState) {
        fixtureMode = true
        fixtureSearchFails = s.searchFails
        signedIn = s.signedIn
        loading = s.loading
        loaded = s.loaded
        profile = s.profile
        membership = s.membership
        membershipAt = s.membership == nil ? nil : Date()
        library = s.library
        shelves = s.shelves
        sessions = s.sessions
        listed = s.sessions
        regions = s.regions
        problem = s.problem
        challenge = s.challenge
        signInNote = s.signInNote
    }
}
#endif
