// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/reader.hpp"

namespace xsk::utils
{

auto reader::read_i24() -> i32
{
    need(3);

    auto const* at = data_ + pos_;
    // the order of the data, whatever the host's: a swap is relative to the host
    auto const big = swap_ != (std::endian::native == std::endian::big);
    auto const value = big ? (at[0] << 16) | (at[1] << 8) | at[2] : at[0] | (at[1] << 8) | (at[2] << 16);

    pos_ += 3;
    return value;
}

auto reader::read_cstr() -> std::string
{
    need(0);

    auto const* begin = reinterpret_cast<char const*>(data_ + pos_);
    auto const* end = static_cast<char const*>(std::memchr(begin, 0, size_ - pos_));

    if (end == nullptr)
        throw error("reader: string with no end");

    pos_ += static_cast<usize>(end - begin) + 1;
    return std::string{ begin, end };
}

auto reader::read_bytes(usize pos, usize count) const -> std::string
{
    auto out = std::string{};

    out.reserve(count * 3);

    for (auto i = pos; i < pos + count && i < size_; i++)
        std::format_to(std::back_inserter(out), "{:02X} ", data_[i]);

    if (!out.empty())
        out.pop_back();

    return out;
}

auto reader::align(usize size) -> usize
{
    auto const pos = pos_;

    pos_ = (pos_ + (size - 1)) & ~(size - 1);
    return pos_ - pos;
}

} // namespace xsk::utils
