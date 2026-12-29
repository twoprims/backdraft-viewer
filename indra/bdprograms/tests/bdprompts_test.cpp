/**
 * @file bdprompts_test.cpp
 * @brief Tests for BDPrompts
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

#include "../bdprompts.h"

#include "../bdcommand.h"

#include "llsdutil.h"

#include <tut/tut.hpp>

namespace
{
const LLUUID A("11111111-1111-4111-8111-111111111111"), B("22222222-2222-4222-8222-222222222222");
constexpr U32 DEBIT = 1 << 1, KNOWN = ((1 << 21) - 1) & ~1;

std::string error(const std::function<void()>& run)
{
    try { run(); }
    catch (const BDError& e) { return e.what(); }
    return "";
}

BDPrompts::Prompt menu(bool text_box)
{
    LLSD buttons;
    buttons.append("Yes");
    buttons.append("Pay 5");
    LLSD d = LLSD().with("text_box", text_box);
    if (!text_box) d["buttons"] = buttons;
    return { 1, A, "menu", d };
}
}

namespace tut
{
struct prompts_data {};
typedef test_group<prompts_data> prompts_group;
typedef prompts_group::object prompts_test;
prompts_group bdprompts("bdprompts");

template<> template<> void prompts_test::test<1>()
{
    set_test_name("a number is for one prompt only");
    BDPrompts p;
    ensure_equals("first", p.add(A, "menu", LLSD()), 1);
    ensure_equals("the same again", p.add(A, "menu", LLSD()), 0);
    ensure_equals("second", p.add(B, "offer", LLSD()), 2);
    ensure("found", p.get(1).id == A && p.get(2).kind == "offer");
    ensure_equals("removed", p.remove(A), 1);
    ensure_equals("removed twice", p.remove(A), 0);
    ensure_equals("gone", error([&] { p.get(1); }), "Prompt 1 is gone: it was answered, closed or replaced. `pending` lists what is waiting.");
    ensure_equals("never was", error([&] { p.get(7); }), "There is no prompt 7. `pending` lists what is waiting.");
    ensure_equals("zero", error([&] { p.get(0); }), "There is no prompt 0. `pending` lists what is waiting.");
    ensure_equals("a new one doesn't take its number", p.add(A, "menu", LLSD()), 3);
}

template<> template<> void prompts_test::test<2>()
{
    set_test_name("keeps the newest");
    BDPrompts p;
    for (size_t i = 0; i < BDPrompts::MOST + 5; ++i) p.add(LLUUID::generateNewID(), "menu", LLSD());
    ensure_equals("how many", p.all().size(), BDPrompts::MOST);
    ensure_equals("oldest", p.all().front().number, 6);
}

template<> template<> void prompts_test::test<3>()
{
    set_test_name("never grants L$, an experience or what it doesn't know");
    for (int bit = 1; bit <= 20; ++bit)
    {
        const U32 one = 1u << bit;
        ensure_equals("alone " + std::to_string(bit), BDPrompts::mayNotGrant(one, KNOWN, DEBIT, false).has_value(), one == DEBIT);
        ensure("with debit " + std::to_string(bit), BDPrompts::mayNotGrant(one | DEBIT, KNOWN, DEBIT, false).has_value());
        ensure("in an experience " + std::to_string(bit), BDPrompts::mayNotGrant(one, KNOWN, DEBIT, true).has_value());
        ensure("with an unknown one " + std::to_string(bit), BDPrompts::mayNotGrant(one | (1u << 25), KNOWN, DEBIT, false).has_value());
    }
    ensure("the sign bit", BDPrompts::mayNotGrant(0x80000010u, KNOWN, DEBIT, false).has_value());
    ensure("nothing", BDPrompts::mayNotGrant(0, KNOWN, DEBIT, false).has_value());
}

template<> template<> void prompts_test::test<4>()
{
    set_test_name("the answer has to fit the prompt");
    ensure_equals("button", error([] { BDPrompts::checkAnswer(menu(false), LLSD().with("button", "Yes")); }), "");
    ensure_equals("not in the menu", error([] { BDPrompts::checkAnswer(menu(false), LLSD().with("button", "yes")); }), "The menu has no button \"yes\". It has: \"Yes\", \"Pay 5\".");
    std::string logged;
    try { BDPrompts::checkAnswer(menu(false), LLSD().with("button", "yes")); } catch (const BDError& e) { logged = e.log; }
    ensure_equals("the log gets none of the menu", logged, "The menu has no such button.");
    ensure_equals("text for a menu", error([] { BDPrompts::checkAnswer(menu(false), LLSD().with("text", "Yes")); }), "This prompt takes `button`.");
    ensure_equals("button for a text box", error([] { BDPrompts::checkAnswer(menu(true), LLSD().with("button", "Yes")); }), "This prompt takes `text`.");
    ensure_equals("text box, nothing in it", error([] { BDPrompts::checkAnswer(menu(true), LLSD().with("text", "")); }), "");
    ensure_equals("text box, too long", error([] { BDPrompts::checkAnswer(menu(true), LLSD().with("text", std::string(255, 'x'))); }), "The text is too long: Second Life takes 254 bytes.");
    ensure_equals("two at once", error([] { BDPrompts::checkAnswer(menu(false), LLSD().with("button", "Yes").with("grant", true)); }), "This prompt takes `button`.");
    BDPrompts::Prompt permission{ 2, A, "permission", LLSD() }, offer{ 3, B, "offer", LLSD().with("offer", "inventory") }, group{ 4, B, "offer", LLSD().with("offer", "group_invite").with("can_answer", false) };
    ensure_equals("permission", error([&] { BDPrompts::checkAnswer(permission, LLSD().with("grant", false)); }), "");
    ensure_equals("permission, accept", error([&] { BDPrompts::checkAnswer(permission, LLSD().with("accept", true)); }), "This prompt takes `grant`.");
    ensure_equals("offer", error([&] { BDPrompts::checkAnswer(offer, LLSD().with("accept", true)); }), "");
    ensure_equals("not for programs", error([&] { BDPrompts::checkAnswer(group, LLSD().with("accept", true)); }), "Only the person can answer this one, in Backdraft.");
    BDPrompts::Prompt trick{ 5, A, "menu", LLSD().with("buttons", llsd::array("Client_Side_Mute")) };
    ensure("a button named as the viewer's own", !error([&] { BDPrompts::checkAnswer(trick, LLSD().with("button", "Client_Side_Mute")); }).empty());
}
}
