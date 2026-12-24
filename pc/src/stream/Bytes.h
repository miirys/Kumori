#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace kumori {

using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

// Appends numbers in either byte order.
class Writer {
public:
    explicit Writer(std::size_t reserve = 64) { m_data.reserve(reserve); }
    Writer& u8(std::uint8_t v) { m_data.push_back(v); return *this; }
    template <class T> Writer& be(T v) { return put(v, true); }
    template <class T> Writer& le(T v) { return put(v, false); }
    Writer& bytes(View v) { m_data.insert(m_data.end(), v.begin(), v.end()); return *this; }
    Writer& text(std::string_view v) { m_data.insert(m_data.end(), v.begin(), v.end()); return *this; }
    Writer& zeros(std::size_t n) { m_data.resize(m_data.size() + n); return *this; }
    std::size_t size() const { return m_data.size(); }
    std::uint8_t& operator[](std::size_t i) { return m_data[i]; }
    operator View() const { return m_data; }
    const Bytes& data() const { return m_data; }
    Bytes take() { return std::move(m_data); }

private:
    template <class T> Writer& put(T v, bool big)
    {
        for (std::size_t i = 0; i < sizeof(T); ++i) m_data.push_back(std::uint8_t(std::uint64_t(v) >> (8 * (big ? sizeof(T) - 1 - i : i))));
        return *this;
    }
    Bytes m_data;
};

// Reads numbers in either byte order. Past the end it gives zeros and `ok` turns false, so a
// parser checks once at the end instead of before every field.
class Reader {
public:
    explicit Reader(View v) : m_view(v) {}
    bool ok() const { return m_ok; }
    std::size_t left() const { return m_view.size(); }
    View rest() const { return m_view; }
    std::uint8_t u8() { return get<std::uint8_t>(true); }
    template <class T> T be() { return get<T>(true); }
    template <class T> T le() { return get<T>(false); }
    View bytes(std::size_t n)
    {
        if (n > m_view.size()) {
            m_ok = false;
            m_view = {};
            return {};
        }
        const View out = m_view.first(n);
        m_view = m_view.subspan(n);
        return out;
    }
    void skip(std::size_t n) { bytes(n); }

private:
    template <class T> T get(bool big)
    {
        const View b = bytes(sizeof(T));
        std::uint64_t v = 0;
        for (std::size_t i = 0; i < b.size(); ++i) v |= std::uint64_t(b[i]) << (8 * (big ? sizeof(T) - 1 - i : i));
        return T(v);
    }
    View m_view;
    bool m_ok = true;
};

} // namespace kumori
