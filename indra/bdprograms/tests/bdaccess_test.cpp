/**
 * @file bdaccess_test.cpp
 * @brief Tests of who may use the viewer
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

#include "../bdaccess.h"

#include <tut/tut.hpp>

namespace tut
{
struct access_data
{
    const std::string token = BDAccess::newToken(), print = BDAccess::fingerprint(token);

    BDRequest request(const std::string& authorization, const std::string& host = "127.0.0.1:47274")
    {
        BDRequest r;
        r.method = "GET"; r.path = "/api";
        r.headers["host"] = host;
        if (!authorization.empty()) r.headers["authorization"] = authorization;
        return r;
    }
    int status(const BDRequest& r, const std::string& fingerprint)
    {
        auto no = BDAccess::refuse(r, fingerprint, 47274);
        if (no) ensure("the token is never in an answer", no->body.find(token.substr(3, 12)) == std::string::npos);
        return no ? no->status : 0;
    }
};
typedef test_group<access_data> access_group;
typedef access_group::object access_test;
access_group access_tests("bdaccess");

template<> template<> void access_test::test<1>()
{
    set_test_name("tokens are long, random and known only by their fingerprint");
    ensure_equals("start", token.substr(0, 3), "bd_");
    ensure_equals("length", token.size(), size_t(46));
    ensure("two differ", token != BDAccess::newToken());
    ensure_equals("only safe characters", token.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"), std::string::npos);
    ensure_equals("SHA-256", BDAccess::fingerprint("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

template<> template<> void access_test::test<2>()
{
    set_test_name("only the right token is let in");
    ensure_equals("right", status(request("Bearer " + token), print), 0);
    ensure_equals("any case for Bearer", status(request("bearer " + token), print), 0);
    ensure_equals("none", status(request(""), print), 401);
    ensure_equals("no Bearer", status(request(token), print), 401);
    ensure_equals("another", status(request("Bearer " + BDAccess::newToken()), print), 401);
    ensure_equals("part of it", status(request("Bearer " + token.substr(0, 45)), print), 401);
    ensure_equals("the fingerprint itself", status(request("Bearer " + print), print), 401);
    ensure_equals("no token made yet", status(request("Bearer "), ""), 401);
    ensure_equals("no token made yet, with one", status(request("Bearer " + token), ""), 401);
    ensure_equals("nothing's fingerprint", status(request("Bearer "), BDAccess::fingerprint("")), 401);
}

template<> template<> void access_test::test<3>()
{
    set_test_name("web pages and other names are refused, even with the token");
    for (const char* origin : { "https://example.com", "null", "http://127.0.0.1:47274", "" })
    {
        BDRequest r = request("Bearer " + token);
        r.headers["origin"] = origin;
        ensure_equals(std::string("origin ") + origin, status(r, print), 403);
    }
    for (const char* host : { "example.com", "example.com:47274", "127.0.0.1:80", "127.0.0.1", "127.0.0.1.example.com:47274", "" })
        ensure_equals(std::string("host ") + host, status(request("Bearer " + token, host), print), 403);
    ensure_equals("localhost", status(request("Bearer " + token, "LocalHost:47274"), print), 0);
}

template<> template<> void access_test::test<4>()
{
    set_test_name("permissions survive being saved");
    const BDPermissions some{ BDPermission::Read, BDPermission::Change };
    ensure("same", BDAccess::fromText(BDAccess::toText(some)) == some);
    ensure("none", BDAccess::fromText("").empty());
    ensure("unknown ones are left out", BDAccess::fromText("read,everything, change ,") == some);
    ensure_equals("each has a name", BDAccess::names().size(), size_t(10));
}

template<> template<> void access_test::test<5>()
{
    set_test_name("only commands on the list can exist, and none of them can do what is never allowed");
    ensure_equals("how many", BDAccess::commands().size(), size_t(124)); // change this when you add one on purpose
    for (const std::string& name : BDAccess::commands())
    {
        for (const char* never : { "pay", "buy", "money", "debit", "setting", "menu", "key", "click", "press", "trash", "ui", "execute", "eval" })
            ensure(name + " contains " + never, name.find(never) == std::string::npos);
    }
    ensure("on the list", BDAccess::mayExist("object_contents"));
    ensure("not on it", !BDAccess::mayExist("pay") && !BDAccess::mayExist("") && !BDAccess::mayExist("Object_contents"));
}

template<> template<> void access_test::test<6>()
{
    set_test_name("one thing is one line in the log");
    ensure_equals("lines and marks", BDAccess::logLine("a\nb\r\nc\td\x01" "e"), "a b  c d e");
    ensure_equals("not too long", BDAccess::logLine(std::string(1000, 'x')).size(), size_t(303));
    ensure_equals("cut between characters", BDAccess::logLine(std::string(299, 'x') + "\xC3\xA9\xC3\xA9"), std::string(299, 'x') + "...");
}
}
