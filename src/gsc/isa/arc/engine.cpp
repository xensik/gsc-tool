// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/arc/engine.hpp"

namespace xsk::gsc::arc
{

engine::engine()
{
    op_to_code_.fill(-1);
}

auto engine::add_code(u16 id, opcode op) -> void
{
    if (id >= code_to_op_.size())
        code_to_op_.resize(id + usize{ 1 }, opcode::invalid);

    code_to_op_[id] = op;

    // several ids can stand for one opcode, the first one is the one written
    if (auto& code = op_to_code_[static_cast<usize>(op)]; code < 0)
        code = id;
}

auto engine::add_codes(std::span<std::pair<u8, opcode> const> list) -> void
{
    for (auto const& entry : list)
        add_code(entry.first, entry.second);
}

auto engine::add_codes(std::span<std::pair<u16, opcode> const> list) -> void
{
    for (auto const& entry : list)
        add_code(entry.first, entry.second);
}

auto engine::add_hashes(std::span<std::pair<u32, char const*> const> list) -> void
{
    hashes_.reserve(hashes_.size() + list.size());

    for (auto const& entry : list)
        hashes_.insert({ entry.first, entry.second });
}

auto engine::add_hash(u32 id, std::string_view name) -> void
{
    hashes_.insert_or_assign(id, name);
}

auto engine::opcode_id(opcode op) const -> u16
{
    if (auto const id = op_to_code_[static_cast<usize>(op)]; id >= 0)
        return static_cast<u16>(id);

    throw error(std::format("couldn't resolve opcode id for '{}'", opcode_name(op)));
}

auto engine::opcode_at(u16 id) const -> opcode
{
    return id < code_to_op_.size() ? code_to_op_[id] : opcode::invalid;
}

auto engine::hash_id(std::string const& name) const -> u32
{
    if (name.starts_with("_id_"))
        return static_cast<u32>(std::stoul(name.substr(4), nullptr, 16));

    auto const lower = [](char c) { return static_cast<u32>(std::tolower(static_cast<u8>(c))); };

    if (features & feature::hashids)
    {
        // the terminator is hashed with the rest
        auto hash = 16777619u * (lower(name.empty() ? '\0' : name[0]) ^ 1268436527u);

        for (auto i = usize{ 1 }; i <= name.size(); i++)
            hash = 16777619u * (lower(i < name.size() ? name[i] : '\0') ^ hash);

        return hash;
    }

    if (name.empty())
        return 0;

    auto hash = 5381u;

    for (auto const c : name)
        hash = lower(c) + 33 * hash;

    return hash;
}

auto engine::hash_name(u32 id) const -> std::string
{
    auto const itr = hashes_.find(id);

    return itr != hashes_.end() ? std::string{ itr->second } : std::format("_id_{:08X}", id);
}

} // namespace xsk::gsc::arc
