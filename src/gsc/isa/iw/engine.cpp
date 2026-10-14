// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/error.hpp"
#include "xsk/gsc/isa/iw/engine.hpp"
#include "xsk/gsc/engine/iw9.hpp"

namespace xsk::gsc::iw
{

namespace
{

// the 64 bit hash the hashed engines use for names, builtins included
auto hash_name(std::string_view prefix, std::string const& name) -> u64
{
    if (name.starts_with(prefix))
        return std::stoull(name.substr(prefix.size()), nullptr, 16);

    return iw9::hash(name);
}

auto unhash(std::unordered_map<u64, std::string_view> const& map, std::string_view prefix, u64 id) -> std::string
{
    auto const itr = map.find(id);

    return itr != map.end() ? std::string{ itr->second } : std::format("{}{:016X}", prefix, id);
}

} // namespace

engine::engine()
{
    code_to_op_.fill(opcode::count);
    op_to_code_.fill(-1);
}

auto engine::add_codes(std::span<std::pair<u8, opcode> const> list) -> void
{
    for (auto const& entry : list)
    {
        code_to_op_[entry.first] = entry.second;
        op_to_code_[static_cast<usize>(entry.second)] = entry.first;
    }
}

auto engine::add_funcs(std::span<std::pair<u16, char const*> const> list) -> void
{
    add(func_map_, func_map_rev_, list);
}

auto engine::add_meths(std::span<std::pair<u16, char const*> const> list) -> void
{
    add(meth_map_, meth_map_rev_, list);
}

auto engine::add_tokens(std::span<std::pair<u32, char const*> const> list) -> void
{
    add(token_map_, token_map_rev_, list);
}

auto engine::add_func_hashes(std::span<std::pair<u64, char const*> const> list) -> void
{
    add(func_hashes_, list);
}

auto engine::add_meth_hashes(std::span<std::pair<u64, char const*> const> list) -> void
{
    add(meth_hashes_, list);
}

auto engine::add_path_hashes(std::span<std::pair<u64, char const*> const> list) -> void
{
    add(path_hashes_, list);
}

auto engine::add_name_hashes(std::span<std::pair<u64, char const*> const> list) -> void
{
    add(name_hashes_, list);
}

auto engine::set_crypt(std::span<std::pair<crypt, i32> const> list, std::span<u8 const> rots) -> void
{
    crypt_list_ = list;
    crypt_rots_ = rots;
}

auto engine::add_func(std::string const& name, u16 id) -> void
{
    if (func_map_rev_.contains(name) || func_map_.contains(id))
        throw error(std::format("builtin function '{}' already defined", name));

    auto const& kept = added_.emplace_back(name);

    func_map_.insert({ id, kept });
    func_map_rev_.insert({ kept, id });
}

auto engine::add_meth(std::string const& name, u16 id) -> void
{
    if (meth_map_rev_.contains(name) || meth_map_.contains(id))
        throw error(std::format("builtin method '{}' already defined", name));

    auto const& kept = added_.emplace_back(name);

    meth_map_.insert({ id, kept });
    meth_map_rev_.insert({ kept, id });
}

auto engine::add(auto& map, auto& rev, auto const& list) -> void
{
    map.reserve(list.size());
    rev.reserve(list.size());

    for (auto const& entry : list)
    {
        map.insert({ entry.first, entry.second });
        rev.insert({ entry.second, entry.first });
    }
}

auto engine::add(auto& map, auto const& list) -> void
{
    map.reserve(list.size());

    for (auto const& entry : list)
        map.insert({ entry.first, entry.second });
}

auto engine::has_opcode(opcode op) const -> bool
{
    return op_to_code_[static_cast<usize>(op)] >= 0;
}

auto engine::opcode_id(opcode op) const -> u8
{
    if (auto const id = op < opcode::count ? op_to_code_[static_cast<usize>(op)] : i16{ -1 }; id >= 0)
        return static_cast<u8>(id);

    throw error(std::format("couldn't resolve opcode id for '{}'", opcode_name(op)));
}

auto engine::opcode_at(u8 id) const -> opcode
{
    if (auto const op = code_to_op_[id]; op != opcode::count)
        return op;

    throw error(std::format("couldn't resolve opcode enum for '{:02X}'", id));
}

auto engine::func_id(std::string const& name) const -> u16
{
    if (name.starts_with("_func_"))
        return static_cast<u16>(std::stoul(name.substr(6), nullptr, 16));

    if (auto const itr = func_map_rev_.find(name); itr != func_map_rev_.end())
        return itr->second;

    throw error(std::format("couldn't resolve builtin function id for {}", name));
}

auto engine::func_name(u16 id) const -> std::string
{
    auto const itr = func_map_.find(id);

    return itr != func_map_.end() ? std::string{ itr->second } : std::format("_func_{:04X}", id);
}

auto engine::meth_id(std::string const& name) const -> u16
{
    if (name.starts_with("_meth_"))
        return static_cast<u16>(std::stoul(name.substr(6), nullptr, 16));

    if (auto const itr = meth_map_rev_.find(name); itr != meth_map_rev_.end())
        return itr->second;

    throw error(std::format("couldn't resolve builtin method id for {}", name));
}

auto engine::meth_name(u16 id) const -> std::string
{
    auto const itr = meth_map_.find(id);

    return itr != meth_map_.end() ? std::string{ itr->second } : std::format("_meth_{:04X}", id);
}

// 0 for a name that is no token: it is then written out in full
auto engine::token_id(std::string const& name) const -> u32
{
    if (name.starts_with("_id_"))
        return static_cast<u32>(std::stoul(name.substr(4), nullptr, 16));

    auto const itr = token_map_rev_.find(name);

    return itr != token_map_rev_.end() ? itr->second : 0;
}

auto engine::token_name(u32 id) const -> std::string
{
    auto const itr = token_map_.find(id);

    return itr != token_map_.end() ? std::string{ itr->second } : std::format("_id_{:04X}", id);
}

auto engine::func_hash(std::string const& name) const -> u64
{
    return hash_name("_func_", name);
}

auto engine::func_unhash(u64 id) const -> std::string
{
    return unhash(func_hashes_, "_func_", id);
}

auto engine::meth_hash(std::string const& name) const -> u64
{
    return hash_name("_meth_", name);
}

auto engine::meth_unhash(u64 id) const -> std::string
{
    return unhash(meth_hashes_, "_meth_", id);
}

// a script path hashes on its own terms: slashes one way, and 63 bits
auto engine::path_hash(std::string const& name) const -> u64
{
    if (name.starts_with("_id_"))
        return std::stoull(name.substr(4), nullptr, 16);

    auto hash = u64{ 0x47F5817A5EF961BA };

    for (auto const c : name)
    {
        auto byte = static_cast<u8>(c);

        if (byte == '\\')
            byte = '/';
        else if (static_cast<u8>(byte - 65) <= 25)
            byte += 32;

        hash = u64{ 0x100000001B3 } * (u64{ byte } ^ hash);
    }

    return hash & 0x7FFFFFFFFFFFFFFF;
}

auto engine::path_unhash(u64 id) const -> std::string
{
    return unhash(path_hashes_, "_id_", id);
}

auto engine::name_hash(std::string const& name) const -> u64
{
    return hash_name("_id_", name);
}

auto engine::name_unhash(u64 id) const -> std::string
{
    return unhash(name_hashes_, "_id_", id);
}

auto engine::decrypt_string(std::string const& str) const -> std::string
{
    // [type][seed][size + 1][data]: the type picks a row of routines and the seed
    // one of its 43 groups, the first six seeds in group zero and six per group after
    if (crypt_list_.empty() || str.size() < 3 || static_cast<u8>(str[2]) != str.size() - 2)
    {
        return str;
    }

    auto const seed = static_cast<u8>(str[1]);
    auto const [kind, value] = crypt_list_[((static_cast<u8>(str[0]) & 0x3F) * 43) + (seed < 6 ? 0 : ((seed - 6) / 6) + 1)];

    if (kind == crypt::none)
    {
        return str;
    }

    auto const size = static_cast<i32>(str.size() - 3);
    auto data = std::string{};
    auto key = value;

    data.reserve(str.size() - 3);

    for (auto i = 0; i < size; i++)
    {
        auto chr = static_cast<u8>(str[i + 3]);

        if (kind == crypt::rot)
        {
            data += static_cast<char>(std::rotl(chr, crypt_rots_[(value * 254) + i]));
            continue;
        }

        if (kind == crypt::mul)
            key = static_cast<i32>(static_cast<u32>(key) * static_cast<u32>(256 + i)) >> 8;
        else
            key += (kind == crypt::add) ? i : -i;

        // a byte equal to the key is left alone, so the encrypted side never holds a zero
        if (auto const k = static_cast<u8>(key); chr != k)
            chr ^= k;

        data += static_cast<char>(std::rotr(chr, key & 7));
    }

    return data;
}

} // namespace xsk::gsc::iw
