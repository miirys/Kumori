import Foundation

/// SCTP's question for a sign of life (RFC 9260, HEARTBEAT) and its answer, in a packet that is not
/// locked. Written for Kumori.
enum NvstSctpHeartbeat {
    enum Chunk: UInt8 { case question = 4, answer = 5 }

    /// What the packet's questions or answers carry, which is the same in both.
    static func marks(in packet: Data, _ kind: Chunk) -> [Data] {
        let bytes = [UInt8](packet)
        var found: [Data] = []
        var at = 12 // behind the ports, the tag and the checksum
        while at + 4 <= bytes.count {
            let size = Int(bytes[at + 2]) << 8 | Int(bytes[at + 3])
            guard size >= 4, at + size <= bytes.count else { break }
            if bytes[at] == kind.rawValue { found.append(Data(bytes[(at + 4)..<(at + size)])) }
            at += (size + 3) & ~3
        }
        return found
    }
}
