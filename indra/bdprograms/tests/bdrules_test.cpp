/**
 * @file bdrules_test.cpp
 * @brief Tests for BDRules
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * Backdraft Viewer Source Code
 * Copyright (C) 2026, primfire
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 * $/LicenseInfo$
 */

#include "linden_common.h"

#include "../bdrules.h"

#include "../bdcommand.h"

#include <tut/tut.hpp>

namespace
{
const LLUUID A("11111111-1111-4111-8111-111111111111"), B("22222222-2222-4222-8222-222222222222"), C("33333333-3333-4333-8333-333333333333");
const std::vector<BDRules::Thing> THINGS{ { A, "Lamp", 9.f }, { B, "Red box", 2.f }, { C, "Lamp", 4.f } };

std::string refusal(const std::string& wanted)
{
    try { BDRules::pick(THINGS, wanted, "object"); }
    catch (const BDError& e) { return e.what(); }
    return "";
}
}

namespace tut
{
struct rules_data {};
typedef test_group<rules_data> rules_group;
typedef rules_group::object rules_test;
rules_group bdrules("bdrules");

template<> template<> void rules_test::test<1>()
{
    set_test_name("picks by UUID or by the exact name");
    ensure_equals("UUID", BDRules::pick(THINGS, A.asString(), "object"), A);
    ensure_equals("name", BDRules::pick(THINGS, "Red box", "object"), B);
    ensure_equals("part of a name", refusal("Red"), "No object here is called \"Red\".");
    ensure_equals("other capitals", refusal("red box"), "No object here is called \"red box\".");
    ensure_equals("unknown UUID", refusal("44444444-4444-4444-8444-444444444444"), "No object here has the UUID 44444444-4444-4444-8444-444444444444.");
}

template<> template<> void rules_test::test<2>()
{
    set_test_name("never guesses between two of the same name");
    ensure_equals("both are named", refusal("Lamp"), "2 objects are called \"Lamp\". Give the UUID: " + A.asString() + ", " + C.asString() + ".");
}

template<> template<> void rules_test::test<3>()
{
    set_test_name("nearest first, within the limits");
    auto all = BDRules::nearest(THINGS, 32.f, "", 50);
    ensure_equals("all", all.size(), size_t(3));
    ensure("in order", all[0].id == B && all[1].id == C && all[2].id == A);
    ensure_equals("radius", BDRules::nearest(THINGS, 4.f, "", 50).size(), size_t(2));
    auto lamps = BDRules::nearest(THINGS, 32.f, "LAM", 1);
    ensure("part of the name, and the most", lamps.size() == 1 && lamps[0].id == C);
}

template<> template<> void rules_test::test<4>()
{
    set_test_name("which text may be read");
    ensure("script, copy and modify", !BDRules::mayNotRead(true, true, true, false));
    ensure("script, no modify", BDRules::mayNotRead(true, true, false, false).has_value());
    ensure("script, no copy", BDRules::mayNotRead(true, false, true, false).has_value());
    ensure("notecard, copy", !BDRules::mayNotRead(false, true, false, false));
    ensure("notecard, no copy", BDRules::mayNotRead(false, false, true, false).has_value());
    ensure("RLV, script", BDRules::mayNotRead(true, true, true, true).has_value());
    ensure("RLV, notecard", BDRules::mayNotRead(false, true, true, true).has_value());
}

template<> template<> void rules_test::test<5>()
{
    set_test_name("finds names by words or wildcards");
    ensure("all the words", BDRules::matches("Red Leather Boots", "boots red"));
    ensure("one is missing", !BDRules::matches("Red Leather Boots", "boots blue"));
    ensure("wildcards fit the whole name", BDRules::matches("Boots v2", "boots v?") && BDRules::matches("Boots v2", "*V2") && BDRules::matches("abcabd", "*abd"));
    ensure("and not a part", !BDRules::matches("My Boots v2", "boots*") && !BDRules::matches("Boots", "boots?"));
    ensure("nothing fits nothing", !BDRules::matches("Boots", "") && !BDRules::matches("Boots", "  "));
    ensure("many stars end soon", !BDRules::matches(std::string(120, 'a'), "*a*a*a*a*a*a*a*a*a*a*a*b"));
}
}
