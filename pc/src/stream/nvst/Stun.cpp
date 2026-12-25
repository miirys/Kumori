#include "stream/nvst/Stun.h"

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

namespace kumori::stun {

static constexpr std::uint32_t Cookie = 0x2112a442;
enum : std::uint16_t { Request = 0x0001, Success = 0x0101, UserName = 0x0006, Integrity = 0x0008, MappedAddress = 0x0020, Fingerprint = 0x8028 };

static std::uint32_t crc32(View data)
{
    std::uint32_t c = ~0u;
    for (const auto b : data) {
        c ^= b;
        for (int i = 0; i < 8; ++i) c = c & 1 ? c >> 1 ^ 0xedb88320u : c >> 1;
    }
    return ~c;
}

// Header, one attribute, then the two that prove it. Each proof covers the bytes before it with
// the length already counting the proof itself.
static Bytes message(std::uint16_t type, View transaction, std::uint16_t attribute, View value, const std::string& password)
{
    Writer w(128);
    w.be(type).be(std::uint16_t(0)).be(Cookie).bytes(transaction);
    const auto length = [&w](std::size_t extra) {
        const std::size_t n = w.size() - 20 + extra;
        w[2] = std::uint8_t(n >> 8);
        w[3] = std::uint8_t(n);
    };
    w.be(attribute).be(std::uint16_t(value.size())).bytes(value).zeros((4 - value.size() % 4) % 4);
    length(24);
    std::uint8_t mac[EVP_MAX_MD_SIZE];
    unsigned macSize = 0;
    HMAC(EVP_sha1(), password.data(), int(password.size()), w.data().data(), w.size(), mac, &macSize);
    w.be(std::uint16_t(Integrity)).be(std::uint16_t(20)).bytes({mac, 20});
    length(8);
    w.be(std::uint16_t(Fingerprint)).be(std::uint16_t(4)).be(crc32(w) ^ 0x5354554eu);
    return w.take();
}

Bytes request(const std::string& user, const std::string& password)
{
    std::uint8_t transaction[12];
    RAND_bytes(transaction, sizeof transaction);
    return message(Request, transaction, UserName, {reinterpret_cast<const std::uint8_t*>(user.data()), user.size()}, password);
}

Bytes answer(View request, const Peer& from, const std::string& password)
{
    std::uint8_t ip[4];
    std::memcpy(ip, &from.ip, 4);
    Writer address(8);
    address.u8(0).u8(1).be(std::uint16_t(from.port ^ (Cookie >> 16)));
    for (int i = 0; i < 4; ++i) address.u8(std::uint8_t(ip[i] ^ (Cookie >> (24 - 8 * i))));
    return message(Success, request.subspan(8, 12), MappedAddress, address, password);
}

bool isMessage(View d)
{
    Reader r(d);
    r.skip(4);
    return d.size() >= 20 && d[0] < 4 && r.be<std::uint32_t>() == Cookie;
}

bool isRequest(View d) { return isMessage(d) && Reader(d).be<std::uint16_t>() == Request; }

} // namespace kumori::stun
