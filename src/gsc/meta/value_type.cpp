// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/meta/value_type.hpp"

namespace xsk::gsc::meta
{

auto to_string(value_type type) -> std::string
{
    if (type == value_type::any)
        return "any";

    // in the order the database lists them
    constexpr auto names = std::to_array<std::pair<value_type, std::string_view>>({
        { value_type::none, "void" },
        { value_type::undefined, "undefined" },
        { value_type::boolean, "bool" },
        { value_type::integer, "int" },
        { value_type::floating, "float" },
        { value_type::string, "string" },
        { value_type::istring, "istring" },
        { value_type::hash, "hash" },
        { value_type::vector, "vector" },
        { value_type::array, "array" },
        { value_type::structure, "struct" },
        { value_type::entity, "entity" },
        { value_type::function, "function" },
        { value_type::animation, "animation" },
        { value_type::animtree, "animtree" },
    });

    auto out = std::string{};

    for (auto const& [bit, name] : names)
    {
        if ((type & bit) != value_type::unknown)
            out += std::format("{}{}", out.empty() ? "" : "|", name);
    }

    return out;
}

} // namespace xsk::gsc::meta
