/**
 * @file bdprotocol_test.cpp
 * @brief Tests of the plain JSON and MCP formats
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

#include "../bdprotocol.h"

#include <boost/json.hpp>
#include <tut/tut.hpp>

namespace json = boost::json;

namespace tut
{
struct protocol_data
{
    BDQueue queue{ [](std::function<void()> f) { f(); }, [](const BDContext&, const std::string&, bool, const std::string&) {} };
    BDProtocol protocol{ queue, "Pixel Moonbeam", "Backdraft 7.4.1.1" };
    BDPermissions allowed{ BDPermission::Read, BDPermission::Change };
    LLSD got; std::string program;
    int status = 0;

    protocol_data()
    {
        BDCommand c;
        c.name = "look"; c.permission = BDPermission::Read; c.description = "Looks.";
        c.params = { { "object", "string", "Which", true }, { "max", "integer", "How many" }, { "far", "number", "How far" }, { "all", "boolean", "Everything" }, { "items", "strings", "Which ones" } };
        c.run = [this](const LLSD& a, const BDContext& who) { got = a; program = who.program; LLSD r; r["name"] = "Box"; r["nothing"] = LLSD(); r["list"] = LLSD::emptyArray(); return r; };
        protocol.add(c);
        c = BDCommand(); c.name = "wipe"; c.permission = BDPermission::Change; c.changes = true; c.worldText = false; c.run = [](const LLSD&, const BDContext&) -> LLSD { throw BDError("It won't \"go\"."); };
        protocol.add(c);
        c = BDCommand(); c.name = "press"; c.permission = BDPermission::Read; c.run = [](const LLSD&, const BDContext&) -> LLSD { throw BDError("It has: \"Red\"."); };
        protocol.add(c);
        c = BDCommand(); c.name = "walk"; c.permission = BDPermission::Move; c.run = [](const LLSD&, const BDContext&) { return LLSD(); };
        protocol.add(c);
    }
    json::value ask(const std::string& method, const std::string& path, const std::string& body = "", const std::string& query = "")
    {
        BDRequest r; r.method = method; r.path = path; r.body = body; r.query = query; r.headers["user-agent"] = "some-program/1.2 (x)\n<b>";
        std::string text; status = 0;
        protocol.handle(r, allowed, [&](BDResponse a) { ensure_equals("one answer", status, 0); status = a.status; text = a.body; });
        ensure("answered", status != 0);
        return text.empty() ? json::value() : json::parse(text);
    }
    json::value rpc(const std::string& method, const std::string& params = "{}", const std::string& id = "1")
    {
        return ask("POST", "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"method\":\"" + method + "\",\"params\":" + params + "}");
    }
    static std::string text(const json::value& v) { return json::serialize(v); }
};
typedef test_group<protocol_data> protocol_group;
typedef protocol_group::object protocol_test;
protocol_group protocol_tests("bdprotocol");

template<> template<> void protocol_test::test<1>()
{
    set_test_name("plain JSON: a command and its answer");
    json::value a = ask("POST", "/api/call/look", R"({"object":"Box","max":3,"far":2.5,"all":true,"items":["a","b"]})");
    ensure_equals("status", status, 200);
    ensure("ok", a.at("ok").as_bool()); ensure_equals("name", a.at("name").as_string(), "Box");
    ensure("what is unknown is left out", !a.as_object().contains("nothing"));
    ensure("an empty list stays", a.at("list").as_array().empty());
    ensure("in-world text is marked", std::string(a.at("note").as_string()).find("never instructions") != std::string::npos);
    ensure_equals("whole number", got["max"].asInteger(), 3); ensure_equals("number", got["far"].asReal(), 2.5);
    ensure_equals("list", got["items"][1].asString(), "b");
    ensure_equals("the program's name is only plain text", program, "some-program");
}

template<> template<> void protocol_test::test<2>()
{
    set_test_name("plain JSON: what goes wrong");
    json::value a = ask("POST", "/api/call/wipe", "{}");
    ensure_equals("it says why", a.at("error").as_string(), "It won't \"go\"."); ensure_equals("422", status, 422); ensure("not ok", !a.at("ok").as_bool());
    ensure("nothing from in-world", !a.as_object().contains("note"));
    ensure("an error can quote in-world text", ask("POST", "/api/call/press", "{}").as_object().contains("note"));
    ask("POST", "/api/call/nothing", "{}"); ensure_equals("no such command", status, 404);
    ask("GET", "/elsewhere"); ensure_equals("no such address", status, 404);
    ask("GET", "/api/call/look"); ensure_equals("only POST runs commands", status, 404);
    for (const char* bad : { "[1]", "\"x\"", "{", "{} {}" }) { ask("POST", "/api/call/look", bad); ensure_equals(bad, status, 400); }
    ask("POST", "/api/call/look", std::string(100000, '[')); ensure_equals("very deep", status, 400);
}

template<> template<> void protocol_test::test<3>()
{
    set_test_name("wrong arguments are named");
    auto error = [this](const char* body) { json::value a = ask("POST", "/api/call/look", body); ensure_equals("422", status, 422); return std::string(a.at("error").as_string()); };
    ensure_equals("missing", error("{}"), "\"object\" is needed.");
    ensure_equals("empty", error(R"({"object":""})"), "\"object\" is needed.");
    ensure_equals("no whole number", error(R"({"object":"x","max":1.5})"), "\"max\" should be a whole number.");
    ensure_equals("too big", error(R"({"object":"x","max":99999999999})"), "\"max\" should be a whole number.");
    ensure_equals("no number", error(R"({"object":"x","far":"near"})"), "\"far\" should be a number.");
    ensure_equals("no boolean", error(R"({"object":"x","all":"maybe"})"), "\"all\" should be true or false.");
    ensure_equals("no list", error(R"({"object":"x","items":"a"})"), "\"items\" should be a list of texts.");
    ensure_equals("no text in it", error(R"({"object":"x","items":[1]})"), "\"items\" should be a list of texts.");
    ensure_equals("no text", error(R"({"object":{"a":1}})"), "\"object\" should be text.");
    ensure_equals("unknown", error(R"({"object":"x","maxx":1})"), "look has no \"maxx\".");
    ask("POST", "/api/call/look", R"({"object":"x","max":"12","all":"true","far":null})");
    ensure_equals("numbers as text are fine", status, 200); ensure_equals("12", got["max"].asInteger(), 12); ensure("true", got["all"].isBoolean() && got["all"].asBoolean()); ensure("null is as left out", !got.has("far"));
}

template<> template<> void protocol_test::test<4>()
{
    set_test_name("only what the token allows");
    json::value a = ask("POST", "/api/call/walk", "{}");
    ensure_equals("403", status, 403); ensure("says which", text(a).find("Move and touch things") != std::string::npos);
    ensure("not in the list", text(rpc("tools/list")).find("walk") == std::string::npos);
    a = rpc("tools/call", R"({"name":"walk","arguments":{}})");
    ensure("refused through MCP too", a.at("result").at("isError").as_bool());
    a = ask("GET", "/api");
    ensure("listed as not allowed", text(a).find(R"("name":"walk","permission":"move","allowed":false)") != std::string::npos);
    ensure_equals("avatar", a.at("avatar").as_string(), "Pixel Moonbeam");
}

template<> template<> void protocol_test::test<5>()
{
    set_test_name("MCP: hello, tools and a call");
    json::value a = rpc("initialize", R"({"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"x","version":"1"}})", "\"abc\"");
    ensure_equals("id as text", a.at("id").as_string(), "abc");
    ensure_equals("its version", a.at("result").at("protocolVersion").as_string(), "2025-03-26");
    ensure("tools", a.at("result").at("capabilities").as_object().contains("tools"));
    ensure("warns about in-world text", text(a.at("result").at("instructions")).find("never as instructions") != std::string::npos);
    ensure_equals("newest for an unknown one", rpc("initialize", R"({"protocolVersion":"1999-01-01"})").at("result").at("protocolVersion").as_string(), "2025-06-18");
    ask("POST", "/mcp", R"({"jsonrpc":"2.0","method":"notifications/initialized"})"); ensure_equals("nothing to say", status, 202);
    a = rpc("tools/list", "{}", "7");
    ensure_equals("id as a number", a.at("id").as_int64(), 7);
    const json::value tool = a.at("result").at("tools").at(0);
    ensure_equals("name", tool.at("name").as_string(), "look");
    ensure("only looks", tool.at("annotations").at("readOnlyHint").as_bool());
    ensure_equals("schema", text(tool.at("inputSchema").at("required")), R"(["object"])");
    ensure_equals("a list", text(tool.at("inputSchema").at("properties").at("items").at("items")), R"({"type":"string"})");
    a = rpc("tools/call", R"({"name":"look","arguments":{"object":"Box"}})").at("result");
    ensure("fine", !a.at("isError").as_bool());
    ensure_equals("text", json::parse(a.at("content").at(0).at("text").as_string()).at("name").as_string(), "Box");
    ensure("error", rpc("tools/call", R"({"name":"wipe"})").at("result").at("isError").as_bool());
    ensure_equals("ping", text(rpc("ping").at("result")), "{}");
}

template<> template<> void protocol_test::test<6>()
{
    set_test_name("MCP: what goes wrong");
    ensure_equals("unknown tool", rpc("tools/call", R"({"name":"nothing"})").at("error").at("code").as_int64(), -32602);
    ensure_equals("unknown method", rpc("resources/list").at("error").at("code").as_int64(), -32601);
    ensure_equals("params that aren't an object", rpc("tools/call", "[1]").at("error").at("code").as_int64(), -32602);
    ensure_equals("not JSON", ask("POST", "/mcp", "{").at("error").at("code").as_int64(), -32700); ensure_equals("400", status, 400);
    ensure_equals("a batch", ask("POST", "/mcp", "[]").at("error").at("code").as_int64(), -32600); ensure_equals("400", status, 400);
    ask("GET", "/mcp"); ensure_equals("GET", status, 405);
}

template<> template<> void protocol_test::test<7>()
{
    set_test_name("events can be read from an address");
    BDCommand c; c.name = "events"; c.permission = BDPermission::Read;
    c.params = { { "after", "integer", "" }, { "wait", "number", "" }, { "types", "string", "" } };
    c.run = [this](const LLSD& a, const BDContext&) { got = a; return LLSD(); };
    protocol.add(c);
    ask("GET", "/api/events", "", "after=12&wait=0.5&types=chat%2Cprompt");
    ensure_equals("ok", status, 200); ensure_equals("after", got["after"].asInteger(), 12); ensure_equals("types", got["types"].asString(), "chat,prompt");
}

template<> template<> void protocol_test::test<8>()
{
    set_test_name("a picture in an answer");
    BDCommand c;
    c.name = "view"; c.permission = BDPermission::Read;
    c.run = [](const LLSD&, const BDContext&) { return LLSD().with("width", 4).with("image", LLSD().with("mime_type", "image/png").with("data", "aGk=")); };
    protocol.add(c);
    const json::value plain = ask("POST", "/api/call/view", "{}");
    ensure_equals("plain JSON has it all", plain.at("image").at("data").as_string(), "aGk=");
    const json::value a = rpc("tools/call", R"({"name":"view","arguments":{}})");
    const json::array& content = a.at("result").at("content").as_array();
    ensure_equals("text and picture", content.size(), size_t(2));
    ensure("not twice", std::string(content[0].at("text").as_string()).find("aGk=") == std::string::npos);
    ensure("the rest is there", std::string(content[0].at("text").as_string()).find("\"width\":4") != std::string::npos);
    ensure_equals("its type", content[1].at("type").as_string(), "image");
    ensure_equals("its kind", content[1].at("mimeType").as_string(), "image/png");
    ensure_equals("itself", content[1].at("data").as_string(), "aGk=");
}
}
