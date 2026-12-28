/**
 * @file bdhttpserver.cpp
 * @brief A small web server for programs on this computer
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

#include "bdhttpserver.h"

#include "llstring.h"

#include <boost/type_traits/is_same.hpp> // websocketpp uses it without including it
#include <websocketpp/config/boost_config.hpp>
#include <websocketpp/config/asio_no_tls.hpp>
#include <websocketpp/server.hpp>

#include <boost/asio/post.hpp>

#include <set>
#include <thread>

using Server = websocketpp::server<websocketpp::config::asio>;

struct BDHttpServer::Impl : std::enable_shared_from_this<BDHttpServer::Impl>
{
    Server server;
    std::thread thread;
    Handler handler;
    std::atomic<bool> stopping{ false };
    U16 port = 0;
    std::set<Server::connection_ptr> waiting; // for their answer: nothing else keeps them. Only its own thread uses this

    bool listen(U16 at)
    {
        try
        {
            server.clear_access_channels(websocketpp::log::alevel::all);
            server.clear_error_channels(websocketpp::log::elevel::all);
            server.set_max_http_body_size(MAX_BODY);
            server.set_validate_handler([this](websocketpp::connection_hdl hdl) // no WebSockets here
            {
                websocketpp::lib::error_code ec;
                if (auto con = server.get_con_from_hdl(hdl, ec)) con->set_status(websocketpp::http::status_code::forbidden);
                return false;
            });
            server.set_http_handler([this](websocketpp::connection_hdl hdl) { onRequest(hdl); });
#if LL_WINDOWS
            // Without this, another program could listen on the same port and be sent the token.
            server.set_tcp_pre_bind_handler([](websocketpp::lib::shared_ptr<boost::asio::ip::tcp::acceptor> acceptor)
            {
                BOOL on = TRUE;
                const int result = ::setsockopt(acceptor->native_handle(), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof(on));
                return result == 0 ? websocketpp::lib::error_code() : websocketpp::error::make_error_code(websocketpp::error::general);
            });
#endif
            server.init_asio();
            websocketpp::lib::error_code ec;
            server.listen(boost::asio::ip::tcp::endpoint(boost::asio::ip::address_v4::loopback(), at), ec);
            if (ec) return false;
            server.start_accept(ec);
            if (ec) return false;
        }
        catch (const std::exception&)
        {
            return false;
        }
        port = at;
        thread = std::thread([this] { run(); });
        return true;
    }

    void run()
    {
        while (!stopping)
        {
            // One bad request must not end the server.
            try { server.run(); return; } catch (const std::exception&) {}
        }
    }

    void onRequest(websocketpp::connection_hdl hdl)
    {
        websocketpp::lib::error_code ec;
        Server::connection_ptr con = server.get_con_from_hdl(hdl, ec);
        if (ec || !con) return;

        BDRequest request;
        request.method = con->get_request().get_method();
        const std::string& target = con->get_resource();
        const size_t mark = target.find('?');
        request.path = target.substr(0, mark);
        if (mark != std::string::npos) request.query = target.substr(mark + 1);
        request.body = con->get_request_body();
        for (const auto& [name, value] : con->get_request().get_headers())
        {
            std::string lower = name;
            LLStringUtil::toLower(lower);
            request.headers[lower] = value;
        }

        con->defer_http_response();
        waiting.insert(con);
        // A program that hangs up is only noticed by reading, so look without taking anything.
        auto byte = std::make_shared<char>();
        con->get_raw_socket().async_receive(boost::asio::buffer(byte.get(), 1), boost::asio::socket_base::message_peek,
            [this, hdl, byte, gone = request.gone](const boost::system::error_code& error, size_t)
            {
                if (!error) return;
                *gone = true;
                if (auto con = hdl.lock()) waiting.erase(std::static_pointer_cast<Server::connection_type>(con));
            });

        std::weak_ptr<Impl> weak = weak_from_this();
        auto answered = std::make_shared<std::atomic<bool>>(false);
        handler(std::move(request), [weak, hdl, answered](BDResponse response)
        {
            std::shared_ptr<Impl> self = weak.lock();
            if (!self || self->stopping || answered->exchange(true)) return;
            Impl* impl = self.get(); // runs on its thread, which ends before it does
            boost::asio::post(self->server.get_io_service(), [impl, hdl, response = std::move(response)] { impl->send(hdl, response); });
        });
    }

    void send(websocketpp::connection_hdl hdl, const BDResponse& response)
    {
        websocketpp::lib::error_code ec;
        Server::connection_ptr con = server.get_con_from_hdl(hdl, ec);
        if (ec || !con || !waiting.erase(con)) return;
        con->set_status(static_cast<websocketpp::http::status_code::value>(response.status));
        con->replace_header("Content-Type", "application/json; charset=utf-8");
        con->replace_header("Cache-Control", "no-store");
        for (const auto& [name, value] : response.headers) con->replace_header(name, value);
        con->set_body(response.body);
        con->send_http_response(ec);
    }

    void stop()
    {
        stopping = true;
        server.stop();
        if (thread.joinable()) thread.join();
        waiting.clear();
    }
};

BDHttpServer::BDHttpServer() = default;
BDHttpServer::~BDHttpServer() { stop(); }

bool BDHttpServer::start(U16 first, U16 last, Handler handler)
{
    stop();
    for (U32 at = first; at <= last; ++at)
    {
        auto impl = std::make_shared<Impl>();
        impl->handler = handler;
        if (impl->listen(static_cast<U16>(at)))
        {
            mImpl = impl;
            return true;
        }
    }
    return false;
}

void BDHttpServer::stop()
{
    if (!mImpl) return;
    mImpl->stop();
    mImpl.reset();
}

U16 BDHttpServer::port() const { return mImpl ? mImpl->port : 0; }
