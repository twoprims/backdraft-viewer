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

template<> template<> void words_test::test<8>()
{
    set_test_name("spots in regions");
    BDWords::Spot s = BDWords::spot(" Da Boom 128 30.5 25 ");
    ensure("with a position", s.region == "Da Boom" && s.has_position && s.position == std::array<F64, 3>{ 128.0, 30.50, 25.0 });
    s = BDWords::spot("Da Boom");
    ensure("without", s.region == "Da Boom" && !s.has_position);
    s = BDWords::spot("Area 51");
    ensure("a number in its name", s.region == "Area 51" && !s.has_position);
    s = BDWords::spot("Area 51 1 2 3");
    ensure("both", s.region == "Area 51" && s.has_position && s.position == std::array<F64, 3>{ 1.0, 2.0, 3.0 });
    for (const char* no : { "", "  ", "1 2 3", "Da Boom 300 1 1", "Da Boom -1 1 1", "Da Boom 1 1 9999" }) ensure(std::string("no spot: ") + no, !refusal([&] { BDWords::spot(no); }).empty());
    ensure_equals("history", BDWords::historyRegion("Shop, big one, Da Boom"), "Da Boom");
    ensure_equals("history without a parcel", BDWords::historyRegion("Area 51"), "Area 51");
    ensure_equals("history with coordinates", BDWords::historyRegion("Shop, Da Boom (10, 20, 30)"), "Da Boom");
    for (const char* no : { "", "Shop, ", "(Hidden region)", "Shop, (Hidden region)" }) ensure(std::string("not history: ") + no, BDWords::historyRegion(no).empty());
}

template<> template<> void words_test::test<9>()
{
    set_test_name("ways to face");
    const auto is = [](const char* text, F32 now, F32 wanted) { const auto h = BDWords::heading(text, now); ensure(text, h && fabsf(*h - wanted) < 0.01f); };
    is("n", 50.f, 0.f); is("NE", 50.f, 45.f); is("southwest", 50.f, 225.f); is("West", 0.f, 270.f); is("90", 0.f, 90.f); is("-90", 0.f, 270.f); is("360", 5.f, 0.f);
    is("left", 0.f, 270.f); is("right", 350.f, 80.f); is("around", 200.f, 20.f);
    for (const char* no : { "", "Pixel", "9x", "nan", "north pole" }) ensure(std::string("no way: ") + no, !BDWords::heading(no, 0.f));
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

template<> template<> void words_test::test<10>()
{
    set_test_name("long text in parts");
    using Parts = std::vector<std::string>;
    ensure("short", BDWords::parts("hello there", 20) == Parts{ "hello there" });
    ensure("just fits", BDWords::parts("hello there", 11) == Parts{ "hello there" });
    ensure("after a space", BDWords::parts("one two three", 8) == Parts{ "one two ", "three" });
    ensure("after a line break", BDWords::parts("one\ntwothree", 8) == Parts{ "one\n", "twothree" });
    ensure("no space", BDWords::parts("abcdefghij", 4) == Parts{ "abcd", "efgh", "ij" });
    ensure("whole characters", BDWords::parts("a\xC3\xA9\xC3\xA9\xC3\xA9", 4) == Parts{ "a\xC3\xA9", "\xC3\xA9\xC3\xA9" });
    ensure("no part of blanks only", BDWords::parts("abcd    ", 4) == Parts{ "abcd" });
    std::string text;
    for (int i = 0; text.size() < 3900; ++i) text += std::to_string(i) + "\xF0\x9F\x99\x82 ";
    text += "END";
    std::string again;
    for (const std::string& part : BDWords::parts(text, 1022)) { ensure("not too long", !part.empty() && part.size() <= 1022); again += part; }
    ensure("nothing lost", again == text);
}

template<> template<> void words_test::test<11>()
{
    set_test_name("nicknames as the viewer hands them out");
    ensure_equals("quoted", BDWords::nickname("'Pix'"), "Pix");
    ensure_equals("its own quotes", BDWords::nickname("''Pix' the cat'"), "'Pix' the cat");
    ensure_equals("one inside", BDWords::nickname("'Pix's'"), "Pix's");
    ensure_equals("not quoted", BDWords::nickname("Pix"), "Pix");
    ensure_equals("none", BDWords::nickname(""), "");
    ensure_equals("a single quote", BDWords::nickname("'"), "'");
}
}
