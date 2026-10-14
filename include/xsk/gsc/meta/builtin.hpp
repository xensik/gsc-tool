// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#pragma once

#include "xsk/stdinc.hpp"
#include "xsk/gsc/meta/param.hpp"
#include "xsk/gsc/meta/value_type.hpp"

namespace xsk::gsc::meta
{

// What is known of one function or method an engine implements: how it is called,
// what it takes and gives back, and what it does. Every field comes from the source
// the database trusts most for it, see meta/README.md.
struct builtin
{
    std::string_view name; // lowercase, as scripts are matched
    bool method;           // called on something: 'ent name()'
    bool dev;              // only in a developer build
    bool server;           // callable from a server script, .gsc
    bool client;           // and from a client script, .csc
    std::string_view on;   // what a method is called on: 'entity', 'player', 'hudelem'
    std::span<param const> params;
    u8 required;   // how many of the params a call must give
    bool variadic; // and takes any number past them
    bool bounded;  // the engine rejects more than params; otherwise what is past them is ignored
    bool checked;  // the counts come from a source that can tell: the engine's own code
    value_type returns;
    std::string_view doc;
    std::string_view example;
    std::string_view sources; // the ids of the sources it was built from, comma separated
};

} // namespace xsk::gsc::meta
