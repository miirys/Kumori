import XCTest
@testable import KumoriLaunch

/// The filters over a stream: their profiles, what is kept, and a profile as text, which can
/// come from anyone. The texts and numbers in `known` were made by the PC app's own code.
final class FiltersTests: XCTestCase {
    private static let known: [(name: String, code: String, numbers: [Float])] = [
        ("empty", "KUMORI1-15874VV6D5P6A81H5E8GZ8G",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("sharpen", "KUMORI1-0X9PGRBJE1JPW0C200S004D4BEJQ0",
         [0.5, 0.01735, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("sharpenPlus", "KUMORI1-119PGRBJE1JPWAR2G803400S4SVJACR",
         [0, 0.008, 0.5, 0.25, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("details", "KUMORI1-0X26AX31D5P760W400A008R02G001SPNWY00",
         [0.14, 0.008, 0, 0, 0.455, 0.2, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("color", "KUMORI1-0N1PYV3FE828800Y0000000036M8N3PN",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0.25, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("brightness", "KUMORI1-2N174TB7D1T6WSBKECG2Y823DXQ78WK1EDT0B180000000000000007XFSNWP",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("night", "KUMORI1-1976JSV8EGG4TVV4CM38201JSG6HKA0",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0.775, 0, 0, 0, 0, 0.59, 0, 0, 0.75, 0, 0]),
        ("mono", "KUMORI1-1N16RRB3DCG2C82QD1MQ8S87G406920K8WCG",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 1, 0, 0.2126, 0.7152, 0.0722, 0, 0.2126, 0.7152, 0.0722, 0, 0.2126, 0.7152, 0.0722, 0, 0, 0.75, 0, 0]),
        ("colorblind", "KUMORI1-191PYV3FE9H6RTBECG48600001J0007KGPHHA",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0.1627896, 0.7250468, 0.1121646, 0, 0.4546946, -0.6453922, 1.190697, 0, 0, 0.75, 0, 0]),
        ("vignette", "KUMORI1-11B6JSVECNT78S89G802G01JZKNAPP8",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.38, 0.375, 0, 0]),
        ("tilt", "KUMORI1-19A6JV3M5N9PGTB6EG58601W00F0005HVG368",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0.6, 0.5, 0.155, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("film", "KUMORI1-117PRS108SMPRV8BG804C018DSXCZBG",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 1, 0, 0.44882, 0.50064, 0.05054, 0, 0.1160796, 0.6904992, 0.0394212, 0, 0.07441, 0.25032, 0.32527, 0, 0, 0.75, 0.14, 0]),
        ("letterbox", "KUMORI1-1566AX3MCNS64VVR1J0G0CPXAXJJE",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0.125]),
        ("ends", "KUMORI1-253Q5GXPREFPAWH0WPJ9R87GKY69J0C200000S02G80000340E200000CKZSR0340G200000CKZSR0340P2ZZ700CKZSR034ZYE0D080003R2000121G0000CG0002C200000S0AGC000034ZYE0Q0G00006834100030V9YF8",
         [0, 0.063, 0, 1, 1.3, -1, 0.9, 0, 0, 0.9, 0.47, 4.545455, 0.5325205, 1.6, -1.3, 1.8, 1.741101, 0, 1, 1, 1, 0, 0, 0, 0.1627896, 0.7250468, 0.1121646, 0, 0.4546946, -0.6453922, 1.190697, 0, 0, 0, 0.35, 0]),
        ("mixed", "KUMORI1-253Q5GXPREFPAWH0WPJ9R87GKY69J0C2012000G2G805A00S0E2006ZZKKZV400E0J200NG0BFZZC00M0P2ZZBQZXVZVC02CZZH0D080BR3R201Q121G06G08003G2C200ZG04RAGC00E024ZYG0Q0G0AM01J34100DGGTG3H4",
         [0.74048, 0.0091, 0.85, 0.25, -1.3, -0.78, 0.126, 0, 0.07, 0.884, 0.326, 4.545455, 0.5964799, -0.288, -0.962, 1.368, 1.180993, 0.2, 1, 1, 0.1553205, 0.5243065, 0.03643007, 0, 0.08953416, 0.3428525, 0.02307777, 0, 0.05624259, 0.1745512, 0.01579803, 0, 0.5985, 0.6075, 0.0875, 0.0675]),
        ("low-brightness", "KUMORI1-0D66YXR5GQZXQZYVZZDZZPZZVEX4J4RZ",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 0.7920352, -0.592, -0.481, -0.333, 1.227736, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
        ("low-color", "KUMORI1-0N66YXS068288000010FZPZZVEX8SW2A",
         [0, 0.008, 0, 0, 0, 0, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, -0.37, 1, 0, 0.6428587, 0.2170088, 0.023104, 0, 0.01461667, 0.4714602, 0.005776, 0, 0.01461667, 0.05425221, 0.445776, 0, 0, 0.75, 0, 0]),
        ("low-details", "KUMORI1-0N66YXS06C1R8000ZZDZZPR0029N9HDS",
         [0, 0.008, 0, 0, -0.481, -0.37, 0, 0, 0, 0.5, 0.02, 4.545455, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0.75, 0, 0]),
    ]

    private func flat(_ n: FilterNumbers) -> [Float] {
        [n.edges, n.wide, n.tilt, n.tone, n.colour, n.mixR, n.mixG, n.mixB, n.shade].flatMap { v in (0..<4).map { v[$0] } }
    }

    /// A profile made on the PC reads here, comes to the same numbers, and is written the same.
    func testProfilesFromThePC() throws {
        for (name, code, numbers) in Self.known {
            var b = FilterBook()
            for i in 0..<3 { b.rename(i, "Other \(i)") }
            XCTAssertNotNil(b.add(code: code), name)
            XCTAssertEqual(b.code, code, name)
            let got = flat(FilterNumbers(b.stack.filter(\.on)))
            XCTAssertEqual(got.count, numbers.count)
            for (i, (a, e)) in zip(got, numbers).enumerated() { XCTAssertEqual(a, e, accuracy: 2e-5, "\(name) \(i)") }
        }
    }

    func testNothingChangesNothing() {
        XCTAssertFalse(FilterNumbers([]).any)
        XCTAssertFalse(FilterNumbers().any)
        for k in FilterKind.all {
            var f = PictureFilter.fresh(k)
            for s in k.sliders { f.values[s.id] = s.rest }
            XCTAssertFalse(FilterNumbers([f]).any, k.id)
        }
    }

    func testKindsMakeSense() {
        XCTAssertEqual(Set(FilterKind.all.map(\.id)).count, FilterKind.all.count)
        XCTAssertEqual(FilterKind.all.map(\.number), Array(1...12))
        for s in FilterKind.all.flatMap(\.sliders) {
            XCTAssertLessThan(s.from, s.to)
            XCTAssertTrue((s.from...s.to).contains(s.rest) && (s.from...s.to).contains(s.start))
            XCTAssertGreaterThanOrEqual(s.stride, 1)
        }
    }

    func testSliders() {
        var b = FilterBook()
        XCTAssertEqual(b.profiles.map(\.name), ["Profile 1", "Profile 2", "Profile 3"])
        b.add("sharpen")
        b.add("sharpen")
        b.add("nonsense")
        XCTAssertEqual(b.stack.count, 1)
        func amount() -> Double? { b.filter("sharpen")?.values["amount"] }
        for (put, got) in [(1e300, 100), (-7, 0), (33.4, 33), (.nan, 33)] as [(Double, Double)] {
            b.set("sharpen", "amount", put)
            XCTAssertEqual(amount(), got)
        }
        b.reset("sharpen")
        XCTAssertEqual(amount(), 50)
        b.setOn("sharpen", false)
        XCTAssertEqual(b.filter("sharpen")?.on, false)
        b.remove("sharpen")
        XCTAssertTrue(b.stack.isEmpty)
    }

    func testProfiles() {
        var b = FilterBook()
        b.create("  Night\n\tRun \u{202E}")
        XCTAssertEqual(b.profile.name, "Night Run")
        b.create("night run")
        XCTAssertEqual(b.profile.name, "night run 2")
        b.rename(4, " \n ")
        XCTAssertEqual(b.profile.name, "night run 2")
        b.erase(0)
        XCTAssertEqual(b.at, 3)
        b.create()
        XCTAssertEqual(b.profile.name, "Profile 1")
        b.create(String(repeating: "x", count: 5000))
        XCTAssertEqual(b.profile.name.count, 32)
        b.create(String(repeating: "x", count: 5000))
        XCTAssertTrue(b.profile.name.hasSuffix(" 2") && b.profile.name.count == 32)
        while b.create() {}
        XCTAssertEqual(b.profiles.count, FilterBook.mostProfiles)
        XCTAssertNil(b.add(code: b.code))
        for _ in 0..<100 { b.erase(0) }
        XCTAssertEqual(b.profiles.count, 1)
        XCTAssertEqual(b.at, 0)
    }

    func testKept() {
        var b = FilterBook()
        b.pick(1)
        b.add("details")
        b.add("color")
        b.setOn("color", false)
        b.set("details", "clarity", -100)
        b.on = false
        XCTAssertEqual(FilterBook(json: b.json), b)
        for broken in ["", "{{{{", "[1,2]", "{}", #"{"on":true,"profile":7,"profiles":[]}"#,
                       #"{"on":"x","profile":-3,"profiles":[7,{"name":4,"filters":{"a":1}},{"filters":[{"id":"sharpen","values":{"amount":"x"}},{"id":"sharpen"},{"id":"later"},5]}]}"#] {
            let c = FilterBook(json: Data(broken.utf8))
            XCTAssertFalse(c.profiles.isEmpty)
            XCTAssertTrue(c.profiles.indices.contains(c.at))
            XCTAssertTrue(c.profiles.allSatisfy { $0.filters.count <= 1 && !$0.name.isEmpty }, broken)
        }
    }

    /// As a chat app gives it back.
    func testTextThatWasHandledRoughly() throws {
        let code = try XCTUnwrap(Self.known.first { $0.name == "ends" }).code
        let rough = "\n \"`" + code.prefix(60) + "\r\n  " + code.dropFirst(60).lowercased() + "`\u{201D} \n"
        var b = FilterBook()
        XCTAssertEqual(b.add(code: rough), "Gr\u{F6}\u{DF}er \u{591C} \u{1F319}")
        XCTAssertEqual(b.code, code)
        XCTAssertEqual(b.add(code: code), "Gr\u{F6}\u{DF}er \u{591C} \u{1F319} 2")
    }

    func testTextThatIsNoProfile() {
        let good = Self.known[1].code
        var changed = Array(good)
        changed[12] = changed[12] == "0" ? "1" : "0"
        for bad in ["", "hello there", "KUMORI1-", "KUMORI2-" + good.dropFirst(8), String(good.dropLast(5)), good + "AAAA",
                    String(changed), good.replacingOccurrences(of: "P", with: "\u{E9}"), String(repeating: "A", count: 100_000),
                    good + String(repeating: " ", count: 5000)] {
            var b = FilterBook()
            XCTAssertNil(b.add(code: bad), String(bad.prefix(40)))
            XCTAssertEqual(b, FilterBook())
        }
    }

    func testChecksum() {
        func hex(_ s: String) -> String { SHA256Sum.of(Array(s.utf8)).map { String(format: "%02x", $0) }.joined() }
        XCTAssertEqual(hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")
        XCTAssertEqual(hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
        XCTAssertEqual(hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")
    }
}
