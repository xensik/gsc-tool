// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"

namespace xsk::gsc
{

// One block of an Infinity Ward function and the local variables it can see, in the
// order their slots sit on the stack. This is the stock compiler's model: a local
// lives in the block that first assigns it, 'init' means its slot exists, and what a
// block passes up to the one around it depends on how the block ends.
struct scope
{
    using ptr = std::unique_ptr<scope>;

    enum abort_type
    {
        abort_none = 0,
        abort_continue = 1,
        abort_break = 2,
        abort_return = 3,
    };

    struct var
    {
        std::string name;
        u8 create;
        bool init;
    };

    abort_type abort{ scope::abort_none };
    u32 loc_end{ 0 }; // the compiler's labels, 0 for none
    u32 loc_cont{ 0 };
    u32 loc_break{ 0 };
    u32 create_count{ 0 };
    u32 public_count{ 0 };
    std::vector<var> vars;
    bool is_last{ false };

    auto transfer_dec(scope::ptr const& child) -> void;
    auto transfer(scope::ptr const& child) -> void;
    auto copy(scope::ptr const& child) const -> void;
    auto append_dec(scope::ptr const& child) -> void;
    auto append(std::vector<scope*> const& childs) -> void;
    auto merge(std::vector<scope*> const& childs) -> void;
    auto init(scope::ptr const& child) -> void;
    auto init(std::vector<scope*> const& childs) -> void;
    auto find(usize start, std::string const& name) -> i32;
};

} // namespace xsk::gsc
