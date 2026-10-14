// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/utils/bytes.hpp"

namespace xsk::utils
{

// Writes numbers and strings into a buffer of its own, in the byte order the data
// has. The buffer grows to whatever is written or moved over, and what is moved
// over without being written reads as zero.
struct writer
{
private:
    std::vector<u8> data_;
    usize pos_{ 0 };
    bool swap_{ false };

public:
    explicit writer(bool big_endian = false) : swap_{ swap_for(big_endian) } {}

    template <scalar T>
    auto write(T value) -> void
    {
        store(room(sizeof(T)), value, swap_);
        pos_ += sizeof(T);
    }

    // the low three bytes, and no more: the byte after them may be written already
    auto write_i24(i32 value) -> void;
    auto write_string(std::string_view text) -> void;
    auto write_cstr(std::string_view text) -> void;

    // empty again, keeping what was allocated
    auto clear() -> void
    {
        data_.clear();
        pos_ = 0;
    }

    auto seek(usize size) -> void { pos(pos_ + size); }
    auto seek_neg(usize size) -> void { pos_ = size <= pos_ ? pos_ - size : 0; }
    auto align(usize size) -> usize;
    auto data() const -> u8 const* { return data_.data(); }
    auto size() const -> usize { return data_.size(); }
    auto pos() const -> usize { return pos_; }

    auto pos(usize pos) -> void
    {
        if (pos > data_.size()) [[unlikely]]
            grow(pos);

        pos_ = pos;
    }

private:
    // the place to write 'bytes' at, made when it is past the end
    auto room(usize bytes) -> u8*
    {
        if (pos_ + bytes > data_.size()) [[unlikely]]
            grow(pos_ + bytes);

        return data_.data() + pos_;
    }

    // Out of line on purpose: inlined into every write it made writing slower than
    // the old fixed buffer, 0.6 to 0.9 times its speed, against 2.3 to 4 times now.
    auto grow(usize size) -> void;
};

} // namespace xsk::utils
