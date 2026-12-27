import Foundation

/// What a profile's filters come to: the numbers PictureFilters.metal draws with. The same sums
/// as the PC app's (`treatment` in pc/src/ui/StreamPicture.cpp). As they stand here they change
/// nothing. The order is the same whatever order the filters were added in: what is found in the
/// picture first, then light, then colour, then what lies on top of it.
struct FilterNumbers: Equatable {
    typealias Four = SIMD4<Float>

    /// Sharpen, what it takes for grain, Sharpen+ on edges and on texture.
    var edges = Four(0, 0, 0, 0)
    /// Clarity, toning, bloom.
    var wide = Four(0, 0, 0, 0)
    /// How much blur, where the sharp part is, half its height, how fast it ends.
    var tilt = Four(0, 0.5, 0.2, 4)
    /// Exposure, contrast, highlights, shadows.
    var tone = Four(1, 0, 0, 0)
    /// Gamma, vibrance, whether there is a mix, whether there is a tone.
    var colour = Four(1, 0, 0, 0)
    var mixR = Four(1, 0, 0, 0)
    var mixG = Four(0, 1, 0, 0)
    var mixB = Four(0, 0, 1, 0)
    /// Vignette, where it begins, grain, height of the bars.
    var shade = Four(0, 0, 0, 0)

    /// The small copies of the picture some filters work from.
    var needsSoft: Bool { wide.x != 0 || wide.y != 0 }
    var needsGlow: Bool { wide.z != 0 }
    var needsBlur: Bool { tilt.x != 0 }

    var any: Bool {
        edges.x != 0 || edges.z != 0 || edges.w != 0 || needsSoft || needsGlow || needsBlur
            || colour.w != 0 || colour.y != 0 || colour.z != 0 || shade.x != 0 || shade.z != 0 || shade.w != 0
    }

    init() {}

    init(_ filters: [PictureFilter]) {
        func of(_ id: String, _ slider: String) -> Double { (filters.first { $0.id == id }?.values[slider] ?? 0) / 100 }

        let fine = 1 - (1 - of("sharpen", "amount")) * (1 - 0.7 * of("details", "sharpen"))
        edges = Self.four(fine, 0.008 + 0.055 * of("sharpen", "grain"), of("sharpenPlus", "amount"), of("sharpenPlus", "texture"))
        wide = Self.four(of("details", "clarity") * 1.3, of("details", "toning"), of("details", "bloom") * 0.9, 0)
        tilt = Self.four(of("tilt", "blur"), 0.5 - 0.4 * of("tilt", "place"), 0.02 + 0.45 * of("tilt", "area"), 1 / 0.22)

        let exposure = of("brightness", "exposure"), contrast = of("brightness", "contrast")
        let highlights = of("brightness", "highlights"), shadows = of("brightness", "shadows"), gamma = of("brightness", "gamma")
        tone = Self.four(exp2(exposure * 2 / 2.2), contrast * 1.6, highlights * (highlights > 0 ? 0.9 : 1.3), shadows * (shadows > 0 ? 1.8 : 0.9))
        let toned = exposure != 0 || contrast != 0 || highlights != 0 || shadows != 0 || gamma != 0
        colour = Self.four(exp2(-0.8 * gamma), of("color", "vibrance"), 0, toned ? 1 : 0)

        let grey = Mix([0.2126, 0.7152, 0.0722, 0.2126, 0.7152, 0.0722, 0.2126, 0.7152, 0.0722])
        var all = Mix.same
        let heat = of("color", "temperature")
        if heat != 0 { all = (heat > 0 ? Mix.each(1, 0.84, 0.52) : Mix.each(0.62, 0.86, 1)).partly(abs(heat)) * all }
        let tint = of("color", "tintAmount")
        if tint > 0 {
            let turn = of("color", "tint") * 100 / 60
            func part(_ at: Double) -> Double {
                1 - 0.75 * (1 - min(max(abs((turn + at).truncatingRemainder(dividingBy: 6) - 3) - 1, 0), 1))
            }
            all = (Mix.each(part(0), part(4), part(2)) * grey.partly(0.5)).partly(tint) * all
        }
        let mono = of("mono", "amount")
        if mono > 0 { all = grey.partly(mono) * all }
        let sepia = of("film", "sepia")
        if sepia > 0 { all = (Mix.each(1, 0.78, 0.5) * grey).partly(sepia) * all }
        let night = of("night", "amount")
        if night > 0 { all = Mix.each(1, 0.55, 0.18).partly(night) * all }
        // What an eye of each kind sees (Machado, Oliveira and Fernandes, 2009) is taken from the
        // colours, and what it misses is moved to where it can be seen. Greys stay as they are.
        func help(_ kind: String, _ sees: [Double], _ moved: [Double]) {
            let much = of("colorblind", kind)
            if much > 0 { all = (Mix.same + Mix(moved) * (Mix.same + Mix(sees).times(-1))).partly(much) * all }
        }
        let toOthers = [0, 0, 0, 0.7, 1, 0, 0.7, 0, 1]
        help("protan", [0.152286, 1.052583, -0.204868, 0.114503, 0.786281, 0.099216, -0.003882, -0.048116, 1.051998], toOthers)
        help("deutan", [0.367322, 0.860646, -0.227968, 0.280085, 0.672501, 0.047413, -0.011820, 0.042940, 0.968881], toOthers)
        help("tritan", [1.255528, -0.076749, -0.178779, -0.078411, 0.930809, 0.147602, 0.004733, 0.691367, 0.303900], [1, 0, 0.7, 0, 1, 0.7, 0, 0, 0])
        if all != .same {
            colour.z = 1
            mixR = Self.four(all.m[0], all.m[1], all.m[2], 0)
            mixG = Self.four(all.m[3], all.m[4], all.m[5], 0)
            mixB = Self.four(all.m[6], all.m[7], all.m[8], 0)
        }
        shade = Self.four(of("vignette", "amount") * 0.95, 0.75 * (1 - of("vignette", "size")), of("film", "grain") * 0.35, of("letterbox", "size") * 0.25)
    }

    private static func four(_ x: Double, _ y: Double, _ z: Double, _ w: Double) -> Four { Four(Float(x), Float(y), Float(z), Float(w)) }

    /// Three by three, row by row.
    private struct Mix: Equatable {
        var m: [Double]
        init(_ m: [Double]) { self.m = m }

        static let same = each(1, 1, 1)
        static func each(_ r: Double, _ g: Double, _ b: Double) -> Mix { Mix([r, 0, 0, 0, g, 0, 0, 0, b]) }

        static func * (a: Mix, b: Mix) -> Mix {
            var out = [Double](repeating: 0, count: 9)
            for i in 0..<9 {
                let row = i / 3 * 3, column = i % 3
                for k in 0..<3 { out[i] += a.m[row + k] * b.m[k * 3 + column] }
            }
            return Mix(out)
        }
        static func + (a: Mix, b: Mix) -> Mix { Mix(zip(a.m, b.m).map(+)) }
        func times(_ k: Double) -> Mix { Mix(m.map { $0 * k }) }
        /// This much of it, and the rest of the colours as they are.
        func partly(_ much: Double) -> Mix { Mix.same.times(1 - much) + times(much) }
    }
}
