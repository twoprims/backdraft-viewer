/**
 * @file bddeletes_test.cpp
 * @brief Tests for BDDeletes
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

#include "../bddeletes.h"

#include "../bdcommand.h"

#include <tut/tut.hpp>

namespace
{
using State = BDDeletes::State;
const LLUUID ROOT("11111111-1111-4111-8111-111111111111"), OTHER("22222222-2222-4222-8222-222222222222");
const LLUUID A("33333333-3333-4333-8333-333333333333"), B("44444444-4444-4444-8444-444444444444");

std::string error(const std::function<void()>& run)
{
    try { run(); }
    catch (const BDError& e) { return e.what(); }
    return "";
}

std::vector<BDDeletes::Item> two() { return { { A, "Old script", "script", "", "a1" }, { B, "Settings", "notecard", "", "b1" } }; }
}

namespace tut
{
struct deletes_data
{
    BDDeletes d;
    S32 open() { S32 n = d.ask(ROOT, ROOT, "Vendor", two(), 100.0); d.shown(n, 100.0); return n; }
};
typedef test_group<deletes_data> deletes_group;
typedef deletes_group::object deletes_test;
deletes_group bddeletes("bddeletes");

template<> template<> void deletes_test::test<1>()
{
    set_test_name("yes, then done");
    const S32 n = open();
    ensure_equals("number", n, 1);
    ensure("asked", d.get(n).state == State::Asked);
    ensure("yes", d.answer(n, true, 102.0));
    ensure("deleting", d.get(n).state == State::Deleting);
    ensure("a second click is nothing", !d.answer(n, false, 103.0));
    d.tick(100000.0);
    ensure("too late to be late", d.get(n).state == State::Deleting);
    d.finish(n, true, "gone");
    ensure("deleted", d.get(n).state == State::Deleted && d.get(n).said == "gone");
}

template<> template<> void deletes_test::test<2>()
{
    set_test_name("keep, at any time");
    const S32 n = open();
    ensure("no", d.answer(n, false, 100.0));
    ensure("kept", d.get(n).state == State::Kept);
    ensure("yes after no", !d.answer(n, true, 110.0) && d.get(n).state == State::Kept);
    d.finish(n, true, "gone");
    ensure("nothing to finish", d.get(n).state == State::Kept);
}

template<> template<> void deletes_test::test<3>()
{
    set_test_name("a click has to come after a second in sight");
    const S32 n = d.ask(ROOT, ROOT, "Vendor", two(), 100.0);
    ensure("never seen", !d.mayClick(n, 150.0) && !d.answer(n, true, 150.0));
    d.shown(n, 150.0);
    ensure("too soon", !d.answer(n, true, 150.9) && d.get(n).state == State::Asked);
    d.shown(n, 151.5);
    ensure("seen since the first time", d.mayClick(n, 151.0) && d.answer(n, true, 151.0));
}

template<> template<> void deletes_test::test<4>()
{
    set_test_name("no answer is no");
    const S32 n = open();
    d.tick(399.0);
    ensure("still open", d.get(n).isOpen() && d.open() && d.open()->number == n);
    d.tick(400.0);
    ensure("late", d.get(n).state == State::Late && !d.open());
    ensure("yes after that", !d.answer(n, true, 401.0));
}

template<> template<> void deletes_test::test<5>()
{
    set_test_name("one box at a time, and the same one for the same question");
    const S32 n = open();
    ensure_equals("same", d.ask(ROOT, ROOT, "Vendor", { two()[1], two()[0] }, 120.0), n);
    ensure("asking again doesn't keep it open", d.get(n).asked == 100.0);
    ensure_equals("other items", error([&] { d.ask(ROOT, ROOT, "Vendor", { two()[0] }, 120.0); }), "Another delete box is open (request 1). One at a time.");
    ensure_equals("other object", error([&] { d.ask(OTHER, OTHER, "Box", two(), 120.0); }), "Another delete box is open (request 1). One at a time.");
    auto renamed = two();
    renamed[0].stamp = "a2";
    ensure("the same items, changed since", !error([&] { d.ask(ROOT, ROOT, "Vendor", renamed, 120.0); }).empty());
    d.answer(n, false, 130.0);
    ensure_equals("a new question", d.ask(ROOT, ROOT, "Vendor", two(), 140.0), 2);
}

template<> template<> void deletes_test::test<6>()
{
    set_test_name("anything changed: nothing is deleted");
    const S32 n = open();
    ensure_equals("the same", d.changed(n, { two()[1], { OTHER, "New", "script", "", "n" }, two()[0] }), "");
    ensure_equals("one gone", d.changed(n, { two()[0] }), "\"Settings\" is no longer inside");
    auto edited = two();
    edited[0].stamp = "a2";
    ensure_equals("one changed", d.changed(n, edited), "\"Old script\" has changed since the box opened");
    d.answer(n, true, 102.0);
    d.finish(n, false, "it changed", true);
    ensure("it can still happen", d.get(n).sent);
    ensure("failed", d.get(n).state == State::Failed);
}

template<> template<> void deletes_test::test<7>()
{
    set_test_name("switching off or logging out is no");
    const S32 n = open();
    d.stop();
    ensure("asked", d.get(n).state == State::Stopped && !d.answer(n, true, 110.0));
    const S32 m = d.ask(ROOT, ROOT, "Vendor", two(), 200.0);
    d.shown(m, 200.0);
    d.answer(m, true, 202.0);
    d.stop();
    ensure("just clicked", d.get(m).state == State::Stopped);
}

template<> template<> void deletes_test::test<8>()
{
    set_test_name("the object stays as it is while its box is open");
    d.refuseChange(ROOT);
    const S32 n = open();
    ensure_equals("open", error([&] { d.refuseChange(ROOT); }), "A delete box about this object is open (request 1). Wait for the person's answer.");
    ensure_equals("another object", error([&] { d.refuseChange(OTHER); }), "");
    d.answer(n, true, 102.0);
    ensure("deleting", !error([&] { d.refuseChange(ROOT); }).empty());
    d.finish(n, true, "");
    ensure_equals("done", error([&] { d.refuseChange(ROOT); }), "");
}

template<> template<> void deletes_test::test<9>()
{
    set_test_name("how many, and which");
    ensure_equals("none", error([&] { d.ask(ROOT, ROOT, "Vendor", {}, 1.0); }), "Name the items to delete, by UUID.");
    std::vector<BDDeletes::Item> many;
    for (int i = 0; i < 51; ++i) many.push_back({ LLUUID::generateNewID(), "x", "script", "", "" });
    ensure_equals("too many", error([&] { d.ask(ROOT, ROOT, "Vendor", many, 1.0); }), "That is 51 items. At most 50 at a time, so that a person can check them.");
    ensure_equals("unknown", error([&] { d.get(9); }), "There is no delete request 9.");
}
}
