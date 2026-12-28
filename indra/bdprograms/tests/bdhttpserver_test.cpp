/**
 * @file bdhttpserver_test.cpp
 * @brief Tests of the web server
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

#include "../bdhttpserver.h"

#include <boost/asio.hpp>
#include <tut/tut.hpp>

#include <chrono>
#include <mutex>
#include <thread>

using boost::asio::ip::tcp;

namespace
{
std::string send(U16 port, const std::string& text, const std::string& address = "127.0.0.1")
{
    boost::asio::io_context io; tcp::socket s(io); boost::system::error_code ec;
    s.connect(tcp::endpoint(boost::asio::ip::make_address(address), port), ec);
    if (ec) return "no connection";
    boost::asio::write(s, boost::asio::buffer(text), ec);
    std::string all; boost::asio::read(s, boost::asio::dynamic_buffer(all), ec);
    return all;
}
std::string ask(const std::string& path, const std::string& body, const std::string& more = "")
{
    return "POST " + path + " HTTP/1.1\r\nHost: x\r\n" + more + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
void echo(BDRequest r, BDReply reply)
{
    reply({ 200, r.method + "|" + r.path + "|" + r.query + "|" + r.body + "|" + r.headers["x-odd"], {} });
}
bool soon(std::function<bool()> what)
{
    for (int n = 0; n < 150; ++n) { if (what()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
    return false;
}
}

namespace tut
{
struct server_data
{
    static constexpr U16 FIRST = 47400;
    BDHttpServer server;

};
typedef test_group<server_data> server_group;
typedef server_group::object server_test;
server_group server_tests("bdhttpserver");

template<> template<> void server_test::test<1>()
{
    set_test_name("passes a request on and answers it");
    ensure("starts", server.start(FIRST, FIRST + 5, echo));
    const std::string a = send(server.port(), ask("/api/call/x?a=1&b=2", "{}", "X-ODD: yes\r\n"));
    ensure("status", has(a, "HTTP/1.1 200"));
    ensure("all parts, header names in lower case: " + a, has(a, "POST|/api/call/x|a=1&b=2|{}|yes"));
    ensure("JSON", has(a, "application/json"));
    ensure("not kept anywhere", has(a, "no-store"));
}

template<> template<> void server_test::test<2>()
{
    set_test_name("takes the next port when one is taken, and says when none is free");
    boost::asio::io_context io;
    tcp::acceptor taken(io, tcp::endpoint(boost::asio::ip::make_address("127.0.0.1"), FIRST));
    ensure("starts", server.start(FIRST, FIRST + 1, echo));
    ensure_equals("next", server.port(), U16(FIRST + 1));
    BDHttpServer second;
    ensure("none free", !second.start(FIRST, FIRST + 1, echo));
    ensure_equals("no port", second.port(), U16(0));
    ensure("the first still answers", has(send(FIRST + 1, ask("/", "")), "200"));
}

template<> template<> void server_test::test<3>()
{
    set_test_name("can't be reached through the network");
    ensure("starts", server.start(FIRST, FIRST + 5, echo));
    boost::asio::io_context io; boost::system::error_code ec;
    for (const auto& e : tcp::resolver(io).resolve(boost::asio::ip::host_name(), "", ec))
    {
        const auto address = e.endpoint().address();
        if (address.is_v4() && !address.is_loopback())
            ensure_equals("a network address", send(server.port(), ask("/", ""), address.to_string()), "no connection");
    }
}

template<> template<> void server_test::test<4>()
{
    set_test_name("refuses what is too big, and WebSockets");
    ensure("starts", server.start(FIRST, FIRST + 5, echo));
    ensure("a big body fits", has(send(server.port(), ask("/", std::string(BDHttpServer::MAX_BODY - 10, 'x'))), "HTTP/1.1 200"));
    ensure("a bigger one doesn't", !has(send(server.port(), ask("/", std::string(BDHttpServer::MAX_BODY + 10, 'x'))), "HTTP/1.1 200"));
    ensure("long headers", !has(send(server.port(), ask("/", "", "X-Long: " + std::string(100000, 'x') + "\r\n")), "HTTP/1.1 200"));
    ensure("WebSocket", has(send(server.port(), "GET / HTTP/1.1\r\nHost: x\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"), "HTTP/1.1 403"));
    ensure("nonsense", !has(send(server.port(), "hello\r\n\r\n"), "HTTP/1.1 200"));
    ensure("still works", has(send(server.port(), ask("/", "")), "HTTP/1.1 200"));
}

template<> template<> void server_test::test<5>()
{
    set_test_name("answers later, from another thread, in any order");
    std::mutex m; std::vector<BDReply> held;
    ensure("starts", server.start(FIRST, FIRST + 5, [&](BDRequest, BDReply r) { std::lock_guard l(m); held.push_back(r); }));
    std::string a, b;
    std::thread one([&] { a = send(server.port(), ask("/", "")); });
    ensure("first", soon([&] { std::lock_guard l(m); return held.size() == 1; }));
    std::thread two([&] { b = send(server.port(), ask("/", "")); });
    ensure("second", soon([&] { std::lock_guard l(m); return held.size() == 2; }));
    held[1]({ 200, "for two", {} }); two.join();
    held[0]({ 422, "for one", { { "X-More", "here" } } }); one.join();
    held[0]({ 200, "again", {} }); // answering twice does nothing
    ensure("two: " + b, has(b, "for two")); ensure("one: " + a, has(a, "422") && has(a, "for one") && has(a, "X-More: here"));
}

template<> template<> void server_test::test<6>()
{
    set_test_name("notices when the program hangs up");
    std::mutex m; std::vector<BDReply> held; std::shared_ptr<std::atomic<bool>> gone;
    ensure("starts", server.start(FIRST, FIRST + 5, [&](BDRequest q, BDReply r) { std::lock_guard l(m); gone = q.gone; held.push_back(r); }));
    {
        boost::asio::io_context io; tcp::socket s(io);
        s.connect(tcp::endpoint(boost::asio::ip::make_address("127.0.0.1"), server.port()));
        boost::asio::write(s, boost::asio::buffer(ask("/", "")));
        ensure("arrives", soon([&] { std::lock_guard l(m); return held.size() == 1; }));
        ensure("still there", !*gone);
    }
    ensure("gone", soon([&] { return gone->load(); }));
    held[0]({ 200, "nobody", {} });
    server.stop();
}

template<> template<> void server_test::test<7>()
{
    set_test_name("stops at once, with a request waiting, and can start again");
    std::mutex m; std::vector<BDReply> held;
    ensure("starts", server.start(FIRST, FIRST + 5, [&](BDRequest, BDReply r) { std::lock_guard l(m); held.push_back(r); }));
    const U16 port = server.port(); std::string a = "?";
    std::thread one([&] { a = send(port, ask("/", "")); });
    ensure("arrives", soon([&] { std::lock_guard l(m); return held.size() == 1; }));
    const auto t = std::chrono::steady_clock::now();
    server.stop(); one.join();
    ensure("within a second", std::chrono::steady_clock::now() - t < std::chrono::seconds(1));
    held[0]({ 200, "too late", {} });
    ensure_equals("nothing sent", a, "");
    ensure_equals("not listening", send(port, ask("/", "")), "no connection");
    ensure_equals("no port", server.port(), U16(0));
    ensure("starts again", server.start(FIRST, FIRST + 5, echo));
    ensure_equals("on the same port", server.port(), port);
    ensure("answers", has(send(server.port(), ask("/", "")), "200"));
    server.stop(); server.stop();
}
}
