import Foundation

/// The session service names a rig after its card and the server it stands in, "4080h / L40S".
/// The card is what a player knows, so that is what the stats say.
enum RigName {
    /// Server cards that come without a number, by what GeForce NOW sells them as.
    private static let servers = [("L40", "RTX 4080"), ("A10", "RTX 3080"), ("T10", "RTX 2080")]

    static func of(_ gpu: String) -> String {
        if let card = gpu.range(of: "(?<![0-9])[2-9]0[5-9]0(?![0-9])", options: .regularExpression) { return "RTX \(gpu[card])" }
        if let known = servers.first(where: { gpu.range(of: $0.0, options: .caseInsensitive) != nil }) { return known.1 }
        return gpu.replacingOccurrences(of: "_", with: " ").split(whereSeparator: \.isWhitespace).joined(separator: " ")
    }
}
