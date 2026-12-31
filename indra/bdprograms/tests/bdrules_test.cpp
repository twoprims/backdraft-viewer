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

#include <map>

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

namespace
{
std::string reason(const std::function<void()>& run)
{
    try { run(); }
    catch (const BDError& e) { return e.what(); }
    return "";
}
}

template<> template<> void rules_test::test<6>()
{
    set_test_name("what can't be copied only moves when that is asked for");
    ensure("copies", !BDRules::moves("X", true, true, false));
    ensure("copies, though a move is fine too", !BDRules::moves("X", true, true, true));
    ensure("moves", BDRules::moves("X", false, true, true));
    ensure_equals("not asked for", reason([] { BDRules::moves("X", false, true, false); }), "\"X\" can't be copied, so it would move and leave where it is now. Use allow_move if that is meant.");
    ensure_equals("neither", reason([] { BDRules::moves("X", false, false, true); }), "\"X\" can't be copied, and it can't be moved either.");
}

template<> template<> void rules_test::test<7>()
{
    set_test_name("what the next owner may get");
    const BDRules::Next all{ true, true, true };
    ensure("all", !BDRules::mayNotGive(all, all));
    ensure("less", !BDRules::mayNotGive({ false, false, true }, all));
    ensure_equals("neither copy nor transfer", BDRules::mayNotGive({ false, true, false }, all).value_or(""), "What the next owner can't copy has to stay transferable.");
    ensure_equals("more than there is", BDRules::mayNotGive(all, { true, false, true }).value_or(""), "The next owner can't get modify: the item doesn't allow it.");
}

template<> template<> void rules_test::test<8>()
{
    set_test_name("embedded items stay in a notecard");
    const std::string first = "\xF4\x80\x80\x80", second = "\xF4\x80\x80\x81", third = "\xF4\x80\x80\x82";
    ensure("none", !BDRules::mayNotReplace("plain", 0));
    ensure("both", !BDRules::mayNotReplace("see " + second + " and " + first, 2));
    ensure_equals("one lost", BDRules::mayNotReplace("see " + first, 2).value_or(""), "The notecard holds 2 embedded items, and the new text leaves out 1. Keep their characters from read_object_text.");
    ensure("one that isn't there", BDRules::mayNotReplace(first + third, 1).has_value());
    ensure("one in a notecard without any", BDRules::mayNotReplace(first, 0).has_value());
}

template<> template<> void rules_test::test<9>()
{
    set_test_name("compile errors with the lines an editor shows");
    ensure_equals("lsl", BDRules::compileError("(2, 4) : ERROR : Syntax error"), "line 3, column 5: Syntax error");
    ensure_equals("warning", BDRules::compileError("(0, 0) : WARN : unused: x"), "line 1, column 1: WARN: unused: x");
    ensure_equals("lua", BDRules::compileError("lsl_script:12: expected 'end'"), "line 12: expected 'end'");
    ensure_equals("no line break at the end", BDRules::compileError("(5, 4) : ERROR : Syntax error\n"), "line 6, column 5: Syntax error");
    ensure_equals("other", BDRules::compileError("Byte code assembly failed"), "Byte code assembly failed");
    ensure_equals("huge", BDRules::compileError("(99999999999, 1) : ERROR : x"), "(99999999999, 1) : ERROR : x");
}

template<> template<> void rules_test::test<10>()
{
    set_test_name("backup names can't leave their folder");
    const LLUUID id("abcdef12-1111-4111-8111-111111111111");
    ensure_equals("plain", BDRules::backupName("143205", "Vendor Panel", "Settings", id, false), "143205 Vendor Panel - Settings abcdef12.txt");
    ensure_equals("script", BDRules::backupName("143205", "Vendor", "Main 1.6.1", id, true), "143205 Vendor - Main 1.6.1 abcdef12.lsl");
    ensure_equals("paths", BDRules::backupName("143205", "..\\..", "../../x:y*\n", id, false), "143205 .._.. - .._.._x_y__ abcdef12.txt");
    ensure_equals("other letters", BDRules::backupName("143205", "", "caf\xC3\xA9", id, false), "143205 unnamed - caf__ abcdef12.txt");
    ensure("long", BDRules::backupName("143205", std::string(300, 'a'), std::string(300, 'b'), id, false).size() < 130);
}

template<> template<> void rules_test::test<11>()
{
    set_test_name("an attachment point by its name or number");
    const std::map<S32, std::string> points{ { 5, "Left Hand" }, { 6, "Right Hand" }, { 31, "Center 2" }, { 34, "Top Left" }, { 36, "Bottom" } };
    ensure_equals("name", BDRules::point(points, "Left Hand"), 5);
    ensure_equals("other capitals and marks", BDRules::point(points, " left_hand "), 5);
    ensure_equals("with HUD in front", BDRules::point(points, "HUD top left"), 34);
    ensure_equals("number", BDRules::point(points, "31"), 31);
    for (const char* no : { "", "hand", "7", "0", "-5", "5x", "99999999999999", "HUD" }) ensure_equals(std::string("no point ") + no, BDRules::point(points, no), 0);
}

template<> template<> void rules_test::test<12>()
{
    set_test_name("adds text on a line of its own");
    ensure_equals("new line", BDRules::added("one", "two"), "one\ntwo");
    ensure_equals("already there", BDRules::added("one\n", "two"), "one\ntwo");
    ensure_equals("to nothing", BDRules::added("", "two"), "two");
}

template<> template<> void rules_test::test<14>()
{
    set_test_name("who can hear the avatar");
    ensure_equals("near", BDRules::hears(9.9f), "whisper");
    ensure_equals("in the room", BDRules::hears(10.1f), "talk");
    ensure_equals("at 20 m", BDRules::hears(20.f), "talk");
    ensure_equals("farther", BDRules::hears(20.1f), "shout");
    ensure_equals("too far", BDRules::hears(100.1f), "no");
}

template<> template<> void rules_test::test<13>()
{
    set_test_name("what came and went");
    const std::vector<BDRules::Thing> before{ { A, "Hat" }, { B, "Shoes" } }, after{ { B, "Shoes" }, { C, "Cap" } };
    const auto off = BDRules::missing(before, after), on = BDRules::missing(after, before);
    ensure("came off", off.size() == 1 && off[0].id == A);
    ensure("came on", on.size() == 1 && on[0].id == C);
}

template<> template<> void rules_test::test<15>()
{
    set_test_name("a new place in a list");
    ensure_equals("up", BDRules::moved("up", 2, 4), 1);
    ensure_equals("down", BDRules::moved("Down", 2, 4), 3);
    ensure_equals("top", BDRules::moved("top", 2, 4), 0);
    ensure_equals("bottom", BDRules::moved("bottom", 0, 4), 3);
    ensure_equals("number", BDRules::moved("2", 3, 4), 1);
    ensure_equals("already there", BDRules::moved("top", 0, 4), 0);
    for (const char* no : { "", "0", "5", "-1", "2x", "sideways", "99999999999" })
    {
        bool refused = false;
        try { BDRules::moved(no, 1, 4); } catch (const BDError&) { refused = true; }
        ensure(std::string("refused: ") + no, refused);
    }
}

template<> template<> void rules_test::test<16>()
{
    set_test_name("places on a face and in its picture");
    const auto is = [](const std::string& what, const std::pair<F64, F64>& got, F64 a, F64 b) { ensure(what, std::abs(got.first - a) < 1e-6 && std::abs(got.second - b) < 1e-6); };
    is("plain", BDRules::toPicture({}, 0.25, 0.75), 0.25, 0.75);
    is("quarter of an atlas", BDRules::toPicture({ 0.5, 0.5, 0.25, -0.25, 0 }, 0.5, 0.5), 0.75, 0.25);
    is("turned", BDRules::toPicture({ 1, 1, 0, 0, 1.5707963267948966 }, 1.0, 0.5), 0.5, 0.0);
    for (const BDRules::Laid& laid : { BDRules::Laid{}, BDRules::Laid{ 0.5, 0.5, 0.25, -0.25, 0 }, BDRules::Laid{ 1, 1, 0, 0, 0.7 }, BDRules::Laid{ -1, 1, 0, 0, 0 }, BDRules::Laid{ 0.25, 2, 0.6, 0.1, 0.3 } })
    {
        const auto picture = BDRules::toPicture(laid, 0.4, 0.55);
        const auto face = BDRules::toFace(laid, picture.first - std::floor(picture.first), picture.second - std::floor(picture.second));
        ensure("found", face.has_value());
        const auto again = BDRules::toPicture(laid, face->first, face->second);
        ensure("the same place in the picture", std::abs((again.first - picture.first) - std::round(again.first - picture.first)) < 1e-6 && std::abs((again.second - picture.second) - std::round(again.second - picture.second)) < 1e-6);
    }
    is("back from an atlas", *BDRules::toFace({ 0.5, 0.5, 0.25, -0.25, 0 }, 0.75, 0.25), 0.5, 0.5);
    ensure("not shown", !BDRules::toFace({ 0.5, 0.5, 0.25, -0.25, 0 }, 0.25, 0.25));
    ensure("no repeats at all", !BDRules::toFace({ 0, 1, 0, 0, 0 }, 0.25, 0.25));
}

template<> template<> void rules_test::test<17>()
{
    set_test_name("alerts that say why nothing was rezzed");
    ensure("place", BDRules::refusesRez("Can't rez object: failed to calculate rez position."));
    ensure("land", BDRules::refusesRez("Can't rez object 'Box' at { 1, 2, 3 } on parcel 'Shop' in region Here because the owner of this land does not allow it."));
    ensure("new", BDRules::refusesRez("Can't create object because the parcel is full."));
    for (const char* no : { "Unable to create new object. The region is full.", "Failed to place object at specified location.  Please try again.", "Attempt to rez an object failed.",
                            "You are not currently allowed to create objects.", "You can't create multiple objects here.", "Rez failed, requested object took too long to load.",
                            "Your access privileges don't allow you to create objects there.", "You cannot build objects here because doing so would overflow the parcel.",
                            "Can't create object because \nthe parcel is full.", "Insufficient permissions to rez the object(s)." })
    {
        ensure(std::string("refusal: ") + no, BDRules::refusesRez(no));
    }
    ensure("a landmark", !BDRules::refusesRez("Cannot create landmark."));
    ensure("no refusal", !BDRules::refusesRez("Your object 'Box' has been returned to your inventory."));
    ensure("whatever the capitals", BDRules::refusesRez("CANNOT REZ OBJECT"));
    ensure("something else", !BDRules::refusesRez("The region is restarting in 5 minutes."));
    ensure("a word with rez in it", !BDRules::refusesRez("Can't open Prezzo's door."));
    ensure("nothing", !BDRules::refusesRez(""));
}

template<> template<> void rules_test::test<18>()
{
    set_test_name("who sent a notice, in the forms a name comes in");
    ensure("full name", BDRules::sameSender("pixel.moonbeam", "Pixel Moonbeam"));
    ensure("username", BDRules::sameSender("pixel.moonbeam", "pixel.moonbeam"));
    ensure("listed in full", BDRules::sameSender("Pixel Moonbeam", "pixel.moonbeam"));
    ensure("one name", BDRules::sameSender("pixel", "Pixel Resident"));
    ensure("one name, short", BDRules::sameSender("pixel", "Pixel"));
    ensure("a UUID for a name", BDRules::sameSender("pixel.moonbeam", "11111111-2222-3333-4444-555555555555"));
    ensure("someone else", !BDRules::sameSender("pixel.moonbeam", "Pixel Sunbeam"));
    ensure("no name", !BDRules::sameSender("pixel.moonbeam", ""));
}
}
