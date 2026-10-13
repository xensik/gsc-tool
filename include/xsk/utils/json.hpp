// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

namespace xsk::utils
{

// A JSON value: what a language server reads its requests from and writes its answers
// to. Reading a member or an element that is not there gives null instead of
// throwing, so a message can be picked apart without checking every step.
//
// ponytail: small on purpose. An object is a list searched in order, a number is an
// i64 or an f64, and a text is parsed in one piece. Swap in a library if any of that
// ever shows up in a profile or a message needs more than this.
struct json
{
    using error = std::runtime_error;
    using array = std::vector<json>;
    using member = std::pair<std::string, json>;
    using object = std::vector<member>;

    std::variant<std::nullptr_t, bool, i64, f64, std::string, array, object> value;

    json() = default;
    json(std::nullptr_t) {}
    json(bool v) : value{ v } {}
    json(i32 v) : value{ i64{ v } } {}
    json(u32 v) : value{ i64{ v } } {}
    json(i64 v) : value{ v } {}
    json(usize v) : value{ static_cast<i64>(v) } {}
    json(f64 v) : value{ v } {}
    json(char const* v) : value{ std::string{ v } } {}
    json(std::string_view v) : value{ std::string{ v } } {}
    json(std::string v) : value{ std::move(v) } {}
    json(array v) : value{ std::move(v) } {}
    json(object v) : value{ std::move(v) } {}

    // Throws on a text that is not one JSON value.
    static auto parse(std::string_view text) -> json;
    auto dump() const -> std::string;

    auto is_null() const -> bool { return std::holds_alternative<std::nullptr_t>(value); }
    auto is_string() const -> bool { return std::holds_alternative<std::string>(value); }
    auto is_object() const -> bool { return std::holds_alternative<object>(value); }

    // null when this is not an object or has no such member
    auto operator[](std::string_view key) const -> json const&;
    // null when this is not an array or is shorter than that
    auto operator[](usize index) const -> json const&;

    // what the value holds, or the fallback when it holds something else
    auto str(std::string_view fallback = {}) const -> std::string;
    auto num(i64 fallback = 0) const -> i64;
    auto flag(bool fallback = false) const -> bool;
    auto items() const -> array const&;
};

} // namespace xsk::utils
