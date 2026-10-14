// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/utils/writer.hpp"

namespace xsk::utils
{

auto writer::grow(usize size) -> void
{
    data_.resize(size);
}

auto writer::write_i24(i32 value) -> void
{
    auto* at = room(3);
    auto const bits = static_cast<u32>(value);

    // the order of the data, whatever the host's: a swap is relative to the host
    auto const big = swap_ != (std::endian::native == std::endian::big);

    for (auto i = 0u; i < 3; i++)
        at[i] = static_cast<u8>(bits >> (8 * (big ? 2 - i : i)));

    pos_ += 3;
}

auto writer::write_string(std::string_view text) -> void
{
    std::memcpy(room(text.size()), text.data(), text.size());
    pos_ += text.size();
}

// the text and a zero after it
auto writer::write_cstr(std::string_view text) -> void
{
    auto* at = room(text.size() + 1);

    std::memcpy(at, text.data(), text.size());
    at[text.size()] = 0;
    pos_ += text.size() + 1;
}

auto writer::align(usize size) -> usize
{
    auto const pos = pos_;

    this->pos((pos_ + (size - 1)) & ~(size - 1));
    return pos_ - pos;
}

} // namespace xsk::utils
