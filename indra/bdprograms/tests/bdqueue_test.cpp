/**
 * @file bdqueue_test.cpp
 * @brief Tests of the queue and the events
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

#include "../bdevents.h"
#include "../bdqueue.h"

#include <tut/tut.hpp>

namespace tut
{
struct queue_data
{
    std::deque<std::function<void()>> launched; // coroutines that haven't run yet
    std::vector<std::string> log, answers;
    BDQueue queue{ [this](std::function<void()> f) { launched.push_back(f); },
                   [this](const BDContext& c, const std::string& name, bool ok, const std::string& text) { log.push_back(c.program + " " + name + (ok ? " ok " : " failed ") + text); } };
    std::vector<std::string> ran;

    BDContext who() { return { "tester", { BDPermission::Read }, std::make_shared<std::atomic<bool>>(false) }; }
    BDCommand command(const std::string& name, std::function<LLSD()> run = {})
    {
        BDCommand c;
        c.name = name; c.permission = BDPermission::Read;
        c.run = [this, name, run](const LLSD&, const BDContext&) { ran.push_back(name); return run ? run() : LLSD().with("said", "Did " + name); };
        return c;
    }
    void add(const BDCommand& c) { add(c, who()); }
    void add(const BDCommand& c, const BDContext& context)
    {
        queue.add(c, LLSD::emptyMap(), context, [this, n = c.name](int status, LLSD a) { answers.push_back(n + " " + std::to_string(status) + " " + (a["ok"].asBoolean() ? a["said"] : a["error"]).asString()); });
    }
    void step() { ensure("something to run", !launched.empty()); auto f = launched.front(); launched.pop_front(); f(); }
    void all() { while (!launched.empty()) step(); }
};
typedef test_group<queue_data> queue_group;
typedef queue_group::object queue_test;
queue_group queue_tests("bdqueue");

template<> template<> void queue_test::test<1>()
{
    set_test_name("one at a time, in order");
    add(command("a")); add(command("b"));
    ensure_equals("only one starts", launched.size(), size_t(1));
    ensure("working", queue.isWorking());
    step();
    ensure_equals("a", answers.at(0), "a 200 Did a");
    ensure_equals("then the next", launched.size(), size_t(1));
    step();
    ensure_equals("b", answers.at(1), "b 200 Did b");
    ensure("not working", !queue.isWorking());
    ensure_equals("logged", log.at(1), "tester b ok Did b");
    add(command("c")); all();
    ensure_equals("again", answers.size(), size_t(3));
}

template<> template<> void queue_test::test<2>()
{
    set_test_name("a command added while one waits inside itself doesn't start");
    add(command("a", [this] { add(command("b")); ensure_equals("b waits", launched.size(), size_t(0)); return LLSD(); }));
    step();
    ensure_equals("a is done first", answers.size(), size_t(1));
    all();
    ensure_equals("b ran", ran.back(), "b");
}

template<> template<> void queue_test::test<3>()
{
    set_test_name("whatever a command throws, the next one runs");
    add(command("a", []() -> LLSD { throw BDError("No such thing."); }));
    add(command("b", []() -> LLSD { throw std::out_of_range("inside"); }));
    add(command("c", []() -> LLSD { throw 7; }));
    add(command("d"));
    all();
    ensure_equals("a", answers.at(0), "a 422 No such thing.");
    ensure_equals("b", answers.at(1), "b 500 b failed: inside");
    ensure_equals("c", answers.at(2), "c 500 c failed.");
    ensure_equals("d", answers.at(3), "d 200 Did d");
    ensure_equals("logged", log.at(0), "tester a failed No such thing.");
}

template<> template<> void queue_test::test<4>()
{
    set_test_name("twenty may wait");
    for (int n = 0; n < 21; ++n) add(command("x"));
    ensure("no answer yet", answers.empty());
    add(command("y"));
    ensure_equals("one too many", answers.at(0), "y 422 Too many commands at once. Wait for some to finish.");
    all();
    ensure_equals("the rest ran", ran.size(), size_t(21));
}

template<> template<> void queue_test::test<5>()
{
    set_test_name("Pause refuses, Resume takes again");
    add(command("a")); add(command("b"));
    queue.pause(true);
    ensure_equals("b", answers.at(0), "b 422 Paused in Backdraft.");
    add(command("c"));
    ensure_equals("c", answers.at(1), "c 422 Paused in Backdraft.");
    all();
    ensure_equals("a was running", answers.at(2), "a 200 Did a");
    queue.pause(false); add(command("d")); all();
    ensure_equals("d", answers.at(3), "d 200 Did d");
}

template<> template<> void queue_test::test<20>()
{
    set_test_name("Pause lets a program go on asking about what it began");
    BDCommand c = command("ask");
    c.queued = false;
    c.whilePaused = [](const LLSD& args) { return args.has("request"); };
    auto send = [&](const LLSD& args) { queue.add(c, args, who(), [this](int status, LLSD) { answers.push_back(std::to_string(status)); }); all(); };
    queue.pause(true);
    send(LLSD().with("request", 1)); ensure_equals("a question", answers.back(), "200");
    send(LLSD().with("object", "x")); ensure_equals("something new", answers.back(), "422");
    queue.stop();
    send(LLSD().with("request", 1)); ensure_equals("not after Stop", answers.back(), "422");
}

template<> template<> void queue_test::test<21>()
{
    set_test_name("an error can keep in-world text out of the log");
    add(command("a", []() -> LLSD { throw BDError("The menu has \"secret\".", "There is no such button."); })); all();
    ensure_equals("the program hears all", answers.back(), "a 422 The menu has \"secret\".");
    ensure_equals("the log doesn't", log.back(), "tester a failed There is no such button.");
}

template<> template<> void queue_test::test<6>()
{
    set_test_name("Stop is for good");
    add(command("a")); add(command("b"));
    queue.stop();
    ensure_equals("b", answers.at(0), "b 422 Stopped in Backdraft.");
    all(); queue.pause(false); add(command("c"));
    ensure_equals("c", answers.back(), "c 422 Stopped in Backdraft.");
    ensure_equals("only a ran", ran.size(), size_t(1));
}

template<> template<> void queue_test::test<7>()
{
    set_test_name("a program that hung up no longer gets its turn");
    BDContext left = who();
    add(command("a")); add(command("b"), left); add(command("c"));
    *left.gone = true;
    all();
    ensure_equals("ran", ran.size(), size_t(2));
    ensure_equals("not b", ran.at(1), "c");
}

template<> template<> void queue_test::test<8>()
{
    set_test_name("a command that only waits holds nobody up, and quiet ones aren't logged");
    BDCommand e = command("events"); e.queued = false; e.quiet = true;
    add(e); add(command("a"));
    ensure_equals("both start", launched.size(), size_t(2));
    all();
    ensure_equals("both answer", answers.size(), size_t(2));
    ensure_equals("one is logged", log.size(), size_t(1));
    for (int n = 0; n < 21; ++n) add(e);
    ensure("also limited", answers.back().find("422 Too many") != std::string::npos);
    all(); add(e); all();
    ensure("and free again", answers.back().find("200") != std::string::npos);
}

template<> template<> void queue_test::test<9>()
{
    set_test_name("a queue that is gone does no harm");
    std::deque<std::function<void()>> later; int answered = 0;
    {
        BDQueue q([&](std::function<void()> f) { later.push_back(f); }, [](const BDContext&, const std::string&, bool, const std::string&) {});
        q.add(command("a"), LLSD(), who(), [&](int, LLSD) { ++answered; });
        q.add(command("b"), LLSD(), who(), [&](int, LLSD) { ++answered; });
    }
    while (!later.empty()) { later.front()(); later.pop_front(); }
    ensure("nothing ran", ran.empty());
}

struct events_data
{
    BDEvents events;
    int slept = 0;
    BDContext who(BDPermissions p = { BDPermission::Read, BDPermission::Prompts, BDPermission::ReadChat }) { return { "t", p, std::make_shared<std::atomic<bool>>(false) }; }
    LLSD read(const LLSD& args, const BDContext& c) { return events.read(args, c, [this](F32) { ++slept; }); }
    LLSD read(const LLSD& args) { return read(args, who()); }
};
typedef test_group<events_data> events_group;
typedef events_group::object events_test;
events_group events_tests("bdevents");

template<> template<> void events_test::test<1>()
{
    set_test_name("reads on from a number");
    events.add("chat", BDPermission::ReadChat, LLSD().with("text", "one"));
    events.add("prompt", BDPermission::Prompts, LLSD().with("id", 5));
    LLSD a = read(LLSD().with("after", 0));
    ensure_equals("both", a["events"].size(), size_t(2));
    ensure_equals("data", a["events"][0]["text"].asString(), "one");
    ensure_equals("type", a["events"][1]["type"].asString(), "prompt");
    ensure_equals("number", a["events"][1]["event"].asInteger(), 2);
    ensure("time", a["events"][1].has("time"));
    ensure_equals("next", a["next_after"].asInteger(), 2);
    ensure_equals("nothing more", read(LLSD().with("after", 2))["events"].size(), size_t(0));
    ensure_equals("one type", read(LLSD().with("after", 0).with("types", "prompt, offer"))["events"].size(), size_t(1));
    a = read(LLSD().with("after", 0).with("max", 1));
    ensure_equals("at most", a["events"].size(), size_t(1));
    ensure_equals("then on from there", a["next_after"].asInteger(), 1);
}

template<> template<> void events_test::test<2>()
{
    set_test_name("only shows what the token allows");
    events.add("chat", BDPermission::ReadChat, LLSD().with("text", "private"));
    LLSD a = read(LLSD().with("after", 0), who({ BDPermission::Read }));
    ensure_equals("nothing", a["events"].size(), size_t(0));
    ensure_equals("and moves past it", a["next_after"].asInteger(), 1);
}

template<> template<> void events_test::test<3>()
{
    set_test_name("waits for something new");
    LLSD a = read(LLSD().with("after", 0).with("wait", 2));
    ensure("slept", slept >= 4 && slept <= 20);
    ensure_equals("nothing", a["events"].size(), size_t(0));
    slept = 0;
    a = events.read(LLSD().with("after", 0).with("wait", 50), who(), [this](F32) { if (++slept == 3) events.add("prompt", BDPermission::Prompts, LLSD::emptyMap()); });
    ensure_equals("at once", slept, 3);
    ensure_equals("it", a["events"].size(), size_t(1));
    BDContext left = who(); slept = 0;
    events.read(LLSD().with("after", 1).with("wait", 50), left, [&](F32) { ++slept; *left.gone = true; });
    ensure_equals("not for a program that hung up", slept, 1);
    slept = 0; read(LLSD().with("after", 1).with("wait", 9999));
    ensure("never longer than allowed", slept <= 250);
}

template<> template<> void events_test::test<4>()
{
    set_test_name("says when events were missed or numbers began again");
    for (int n = 0; n < 600; ++n) events.add("prompt", BDPermission::Prompts, LLSD::emptyMap());
    LLSD a = read(LLSD().with("after", 5).with("max", 1000));
    ensure_equals("kept", a["events"].size(), BDEvents::KEPT);
    ensure("missed", a["missed"].asBoolean());
    ensure("not missed", !read(LLSD().with("after", 100))["missed"].asBoolean());
    ensure("a number from another run", read(LLSD().with("after", 9000))["restarted"].asBoolean());
    a = read(LLSD().with("after", 599).with("run", "other"));
    ensure("another run", a["restarted"].asBoolean() && a["events"].size() > 1);
    ensure("this run", !read(LLSD().with("after", 599).with("run", a["run"]))["restarted"].asBoolean());
}

template<> template<> void events_test::test<5>()
{
    set_test_name("the texts of one type since a number");
    events.add("alert", BDPermission::Read, LLSD().with("text", "old"));
    const S32 before = events.last();
    events.add("chat", BDPermission::ReadChat, LLSD().with("text", "private"));
    events.add("alert", BDPermission::Read, LLSD().with("text", "one"));
    events.add("alert", BDPermission::Read, LLSD().with("text", "two"));
    const std::vector<std::string> texts = events.texts("alert", before);
    ensure("those two", texts == std::vector<std::string>{ "one", "two" });
    ensure("none yet", events.texts("alert", events.last()).empty());
}
}
