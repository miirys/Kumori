import Foundation
import OSLog
import Security

/// Keeps the sign-in in the keychain.
enum Keychain {
    private static let account = "tokens"
    private static let service = "app.kumori.tv"
    private static let log = Logger(subsystem: "app.kumori.tv", category: "account")

    private static var query: [String: Any] {
        [kSecClass as String: kSecClassGenericPassword, kSecAttrAccount as String: account, kSecAttrService as String: service]
    }

    static func save(_ data: Data?) {
        guard let data else {
            SecItemDelete(query as CFDictionary)
            return
        }
        // Changed in place. Deleting first left a moment with nothing saved, and an app that
        // was closed in it, or whose add then failed, had lost its sign-in.
        let new: [String: Any] = [kSecValueData as String: data, kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlock]
        var status = SecItemUpdate(query as CFDictionary, new as CFDictionary)
        if status == errSecItemNotFound {
            status = SecItemAdd(query.merging(new) { _, n in n } as CFDictionary, nil)
        }
        if status != errSecSuccess {
            log.error("sign-in not saved: \(status, privacy: .public)")
        }
    }

    static func load() -> Data? {
        var q = query
        q[kSecReturnData as String] = true
        q[kSecMatchLimit as String] = kSecMatchLimitOne
        var out: CFTypeRef?
        guard SecItemCopyMatching(q as CFDictionary, &out) == errSecSuccess else { return nil }
        return out as? Data
    }
}
