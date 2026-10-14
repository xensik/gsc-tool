// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

namespace xsk::utils
{

// What a reader and a writer move in and out of a buffer: a number, never a pointer.
template <typename T>
concept scalar = std::is_arithmetic_v<T> && !std::is_same_v<T, bool>;

// The unsigned integer of the same size, which is what bytes are swapped in.
template <typename T>
using bits_of = std::conditional_t<sizeof(T) == 1, u8, std::conditional_t<sizeof(T) == 2, u16, std::conditional_t<sizeof(T) == 4, u32, u64>>>;

// std::byteswap, which is C++23: one instruction on every compiler this builds with.
template <std::unsigned_integral T>
constexpr auto byteswap(T value) noexcept -> T
{
    if constexpr (sizeof(T) == 1)
        return value;
#if defined(_MSC_VER) && !defined(__clang__)
    else if constexpr (sizeof(T) == 2)
        return _byteswap_ushort(value);
    else if constexpr (sizeof(T) == 4)
        return _byteswap_ulong(value);
    else
        return _byteswap_uint64(value);
#else
    else if constexpr (sizeof(T) == 2)
        return __builtin_bswap16(value);
    else if constexpr (sizeof(T) == 4)
        return __builtin_bswap32(value);
    else
        return __builtin_bswap64(value);
#endif
}

// A value out of bytes and back, in the byte order of the data. 'swap' says that
// order is not the host's. The copy is what makes an unaligned access well defined.
template <scalar T>
auto load(u8 const* src, bool swap) noexcept -> T
{
    auto raw = bits_of<T>{};

    std::memcpy(&raw, src, sizeof(T));
    return std::bit_cast<T>(swap ? byteswap(raw) : raw);
}

template <scalar T>
auto store(u8* dst, T value, bool swap) noexcept -> void
{
    auto raw = std::bit_cast<bits_of<T>>(value);

    if (swap)
        raw = byteswap(raw);

    std::memcpy(dst, &raw, sizeof(T));
}

// whether data in big endian order has to be swapped to be read on this host
constexpr auto swap_for(bool big_endian) noexcept -> bool
{
    return big_endian != (std::endian::native == std::endian::big);
}

} // namespace xsk::utils
