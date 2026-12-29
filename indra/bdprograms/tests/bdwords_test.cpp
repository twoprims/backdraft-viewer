/**
 * @file bdwords_test.cpp
 * @brief Tests for BDWords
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

#include "../bdwords.h"

#include "../bdcommand.h"

#include <tut/tut.hpp>

#include <functional>

namespace
{
std::string refusal(const std::function<void()>& what)
{
    try { what(); }
    catch (const BDError& e) { return e.what(); }
    return "";
}

std::string steps(const std::string& text)
{
    std::string all;
    for (const BDWords::Step& step : BDWords::steps(text)) all += step.direction + "=" + llformat("%.3f", step.meters) + ";";
    return all;
}

std::string turn(const std::string& text)
{
    const BDWords::Turn t = BDWords::turn(text);
    return std::string(1, t.axis) + llformat("%.1f", t.degrees);
}
}

namespace tut
{
struct words_data {};
typedef test_group<words_data> words_group;
typedef words_group::object words_test;
words_group bdwords("bdwords");

template<> template<> void words_test::test<1>()
{
    set_test_name("numbers and ranges");
    ensure("one", BDWords::numbers("3", 0, 7, "face") == std::vector<S32>{ 3 });
    ensure("mixed, each once, in order", BDWords::numbers("5-4, 0 2,4", 0, 7, "face") == std::vector<S32>{ 0, 2, 4, 5 });
    ensure("all", BDWords::numbers("", 0, 7, "face").empty() && BDWords::numbers(" All ", 0, 7, "face").empty());
    ensure_equals("beyond", refusal([] { BDWords::numbers("2,9", 0, 7, "face"); }), "There is no face 9: they are 0 to 7.");
    for (const char* no : { "-1", "1-", "1-2-3", "x", "1.5", "99999999999", "," })
        ensure(std::string("not a number: ") + no, !refusal([&] { BDWords::numbers(no, 0, 7, "face"); }).empty());
}

template<> template<> void words_test::test<2>()
{
    set_test_name("three numbers");
    const std::array<F64, 3> at{ 128, -64.5, 23.25 };
    for (const char* text : { "128, -64.5, 23.25", "<128, -64.5, 23.25>", "128 -64.5 23.25", " 128,-64.5,23.25 " }) ensure(text, BDWords::three(text, "position") == at);
    for (const char* no : { "", "1, 2", "1, 2, 3, 4", "1, 2, x", "1, 2, nan", "1, 2, inf", "1, 2, 1e300", "1,, 2, 3" })
        ensure_equals(std::string("not three: ") + no, refusal([&] { BDWords::three(no, "position"); }), "`position` takes three numbers, such as \"128, 64, 23.5\".");
}

template<> template<> void words_test::test<3>()
{
    set_test_name("colors");
    const std::array<U8, 3> orange{ 255, 136, 0 }, white{ 255, 255, 255 };
    for (const char* text : { "#ff8800", "FF8800", "255, 136, 0", "<255,136,0>" }) ensure(text, BDWords::color(text) == orange);
    ensure("name", BDWords::color(" White ") == white);
    for (const char* no : { "", "#ff880", "#ff88zz", "256, 0, 0", "-1, 0, 0", "reddish" }) ensure(std::string("no color: ") + no, !refusal([&] { BDWords::color(no); }).empty());
    ensure_equals("text", BDWords::colorText(orange), "#ff8800");
}

template<> template<> void words_test::test<4>()
{
    set_test_name("steps in directions");
    ensure_equals("one", steps("up 0.5"), "up=0.500;");
    ensure_equals("two, and centimeters", steps("Forward 1 left 25cm"), "forward=1.000;left=0.250;");
    ensure_equals("marks and units", steps("north 2 m, z -10 mm"), "north=2.000;z=-0.010;");
    for (const char* no : { "", "up", "0.5", "sideways 1", "up 1 2", "up x", "up 1km" }) ensure(std::string("no step: ") + no, !refusal([&] { BDWords::steps(no); }).empty());
}

template<> template<> void words_test::test<6>()
{
    set_test_name("names of people");
    for (const char* name : { "Pixel Moonbeam", "pixel.moonbeam", " PIXEL  moonbeam ", "Pix the Great (pixel.moonbeam)" }) ensure_equals(name, BDWords::username(name), "pixel.moonbeam");
    for (const char* name : { "Pixel", "pixel", "Pixel Resident", "pixel.resident" }) ensure_equals(name, BDWords::username(name), "pixel");
    for (const char* no : { "", " ", "a b c", "a.b.c", ".", "a.", "()", "x;y" }) ensure_equals(std::string("no name: ") + no, BDWords::username(no), "");
}

template<> template<> void words_test::test<7>()
{
    set_test_name("keys of conversations");
    const std::string id = "aaaaaaaa-0000-0000-0000-000000000001";
    ensure("local", BDWords::conversation("local").kind == "local");
    for (const char* kind : { "im", "group", "conf" })
    {
        const BDWords::Conversation c = BDWords::conversation(std::string(kind) + ":" + id);
        ensure(kind, c.kind == kind && c.id.asString() == id);
    }
    for (const std::string& no : { std::string(), std::string("im"), std::string("im:x"), std::string("chat:") + id, id, std::string("im:00000000-0000-0000-0000-000000000000"), std::string("local:") + id })
        ensure("no key: " + no, !refusal([&] { BDWords::conversation(no); }).empty());
}

template<> template<> void words_test::test<5>()
{
    set_test_name("turns");
    ensure_equals("left", turn("left 90"), "u90.0");
    ensure_equals("right", turn("Right 45"), "u-45.0");
    ensure_equals("around", turn("around"), "u180.0");
    ensure_equals("axis", turn("x -15.5"), "x-15.5");
    for (const char* no : { "", "left", "up 5", "around 5", "x", "x 1 2", "x nan" }) ensure(std::string("no turn: ") + no, !refusal([&] { BDWords::turn(no); }).empty());
}
}
