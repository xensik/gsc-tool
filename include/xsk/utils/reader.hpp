// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/utils/bytes.hpp"

namespace xsk::utils
{

// Reads numbers and strings out of a buffer it does not own, in the byte order the
// data has. Reading past the end throws; moving past it does not, the next read does.
struct reader
{
public:
    using error = std::runtime_error;

private:
    u8 const* data_{ nullptr };
    usize size_{ 0 };
    usize pos_{ 0 };
    bool swap_{ false };

public:
    reader() = default;
    explicit reader(std::span<u8 const> data, bool big_endian = false) : data_{ data.data() }, size_{ data.size() }, swap_{ swap_for(big_endian) } {}

    template <scalar T>
    auto read() -> T
    {
        need(sizeof(T));

        auto const value = load<T>(data_ + pos_, swap_);

        pos_ += sizeof(T);
        return value;
    }

    // three bytes, zero extended: the callers shift the sign in themselves
    auto read_i24() -> i32;

    // up to the next zero byte, which is skipped; throws when there is none
    auto read_cstr() -> std::string;

    // 'count' bytes from 'pos' as hex, for messages
    auto read_bytes(usize pos, usize count) const -> std::string;

    auto is_avail() const -> bool { return pos_ < size_; }
    auto seek(usize size) -> void { pos_ += size; }
    auto seek_neg(usize size) -> void { pos_ = size <= pos_ ? pos_ - size : 0; }
    auto align(usize size) -> usize;
    auto data() const -> u8 const* { return data_; }
    auto size() const -> usize { return size_; }
    auto pos() const -> usize { return pos_; }
    auto pos(usize pos) -> void { pos_ = pos; }

private:
    auto need(usize bytes) const -> void
    {
        if (pos_ > size_ || bytes > size_ - pos_)
            throw error("reader: out of bounds");
    }
};

} // namespace xsk::utils
