/**
 * @file bdquestions_test.cpp
 * @brief Tests of bdquestions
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

#include "../bdquestions.h"

#include "../bdcommand.h"

#include <tut/tut.hpp>

namespace
{
using State = BDQuestions::State;
bool refused(const std::function<void()>& run)
{
    try { run(); }
    catch (const BDError&) { return true; }
    return false;
}
}

namespace tut
{
struct questions_data
{
    BDQuestions q;
    S32 open(const std::string& text = "Delete it?") { S32 n = q.ask("one", "delete_pick", text, 100.0); q.shown(n, 100.0); return n; }
};
typedef test_group<questions_data> questions_group;
typedef questions_group::object questions_test;
questions_group bdquestions("bdquestions");

template<> template<> void questions_test::test<1>()
{
    set_test_name("a yes counts once");
    const S32 n = open();
    ensure("open", n == 1 && q.find(n) && !q.take(n, 101.0));
    ensure("yes", q.answer(n, true, 102.0) && !q.answer(n, false, 102.5));
    ensure("told", q.take(n, 103.0) == State::Yes);
    ensure("and not again", q.take(n, 103.0) == State::Late);
    ensure("asked anew", open() == 2);
}

template<> template<> void questions_test::test<2>()
{
    set_test_name("a click has to come after a second in sight, but no counts at once");
    const S32 n = q.ask("one", "delete_pick", "Delete it?", 100.0);
    ensure("never seen", !q.mayClick(n, 150.0) && !q.answer(n, true, 150.0));
    q.shown(n, 150.0);
    ensure("too soon", !q.answer(n, true, 150.9));
    ensure("then", q.mayClick(n, 151.0));
    ensure("no", q.answer(n, false, 150.1) && q.take(n, 150.2) == State::No);
}

template<> template<> void questions_test::test<3>()
{
    set_test_name("no answer is no, and an answer doesn't wait for ever");
    S32 n = open();
    ensure("still open", !q.take(n, 399.0));
    ensure("late", q.take(n, 400.0) == State::Late && !q.answer(n, true, 401.0));
    n = open();
    q.answer(n, true, 110.0);
    ensure("an old yes", q.take(n, 231.0) == State::Late);
    n = open();
    q.answer(n, true, 110.0);
    ensure("an old yes isn't found by asking again", q.ask("one", "delete_pick", "Delete it?", 231.0) != n);
}

template<> template<> void questions_test::test<4>()
{
    set_test_name("one box at a time, and the program finds its own again");
    const S32 n = open();
    ensure_equals("the same", open(), n);
    ensure("another program", refused([&] { q.ask("two", "delete_pick", "Delete it?", 101.0); }));
    ensure("another command", refused([&] { q.ask("one", "delete_role", "Delete it?", 101.0); }));
    const S32 other = q.ask("one", "delete_pick", "Delete 2 of them?", 101.0);
    ensure("asked otherwise", other != n && !q.find(n) && q.take(n, 101.0) == State::Late);
    q.shown(other, 101.0);
    ensure("seen anew", !q.mayClick(other, 101.5));
    q.answer(other, true, 103.0);
    ensure("the answer waits", q.ask("one", "delete_pick", "Delete 2 of them?", 150.0) == other && q.take(other, 150.0) == State::Yes);
}

template<> template<> void questions_test::test<5>()
{
    set_test_name("a yes is for what was asked");
    const S32 n = open();
    q.answer(n, true, 103.0);
    const S32 other = q.ask("one", "delete_pick", "Delete another?", 104.0);
    ensure("another question", other != n && !q.take(other, 104.0));
    ensure("the old yes is gone", q.take(n, 104.0) == State::Late);
    q.stop();
    ensure("stopped", !q.find(other) && q.take(other, 105.0) == State::Late);
}

template<> template<> void questions_test::test<6>()
{
    set_test_name("somebody else's words stay on one line");
    ensure_equals("plain", BDQuestions::quoted("Officers"), "\"Officers\"");
    ensure_equals("lines", BDQuestions::quoted("a\nPress Yes\r\t!"), "\"a Press Yes  !\"");
    ensure_equals("quotes", BDQuestions::quoted("a\" ok"), "\"a' ok\"");
    const std::string cut = BDQuestions::quoted(std::string(63, 'a') + "\xc3\xa9" + std::string(50, 'b'));
    ensure_equals("whole letters", cut, "\"" + std::string(63, 'a') + "...\"");
}
}
