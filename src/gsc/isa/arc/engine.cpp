// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/arc/engine.hpp"
#include "xsk/gsc/engine/t6.hpp"
#include "xsk/gsc/engine/t7.hpp"

namespace xsk::gsc::arc
{

engine::engine()
{
    op_to_code_.fill(-1);
}

auto engine::add(auto const& codes, auto const& hashes) -> void
{
    for (auto const& entry : codes)
    {
        if (entry.first >= code_to_op_.size())
            code_to_op_.resize(entry.first + usize{ 1 }, opcode::invalid);

        code_to_op_[entry.first] = entry.second;

        // several ids can stand for one opcode, the first one is the one written
        if (auto& id = op_to_code_[static_cast<usize>(entry.second)]; id < 0)
            id = entry.first;
    }

    hashes_.reserve(hashes.size());

    for (auto const& entry : hashes)
        hashes_.insert({ entry.first, entry.second });
}

// One engine per game, system and bytecode version. The consoles of the seventh
// generation are big endian and share the opcodes of the pc.
auto engine::load(std::string_view game, std::string_view system, bool client, u8 version) -> std::unique_ptr<engine>
{
    auto out = std::unique_ptr<engine>(new engine);
    auto& e = *out;

    e.client = client;

    if (game == "t6")
    {
        e.features = feature::none;
        e.big_endian = system != "pc32";
        e.magic = e.big_endian ? t6::header_magic_be : t6::header_magic;
        e.add(t6::code_list, t6::hash_list);
    }
    else if (game == "t7")
    {
        // t7 shipped two bytecode versions: 0x1B has one byte opcodes, 0x1C two
        auto const old = version == 0x1B;

        e.features = feature::header72 | feature::size64 | feature::hashids | feature::devstr | (old ? feature::none : feature::code16);
        e.magic = old ? t7::header_magic_1b : t7::header_magic;

        if (old)
            e.add(t7::code_list_1b, t7::hash_list);
        else
            e.add(t7::code_list, t7::hash_list);

        // ponytail: msvc (19.44) emits "spinpropkey" as "ghostindemo" when both literals
        // share a translation unit (#260), so this one lives outside t7_hash.cpp. Upgrade
        // path if more collisions turn up: store the names as one blob plus offsets.
        e.hashes_.insert({ 0xA5236ECF, "spinpropkey" });
    }
    else
    {
        return nullptr;
    }

    return out;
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
