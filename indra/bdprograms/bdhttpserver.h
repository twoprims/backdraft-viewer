/**
 * @file bdhttpserver.h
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

#ifndef BD_HTTPSERVER_H
#define BD_HTTPSERVER_H

#include "stdtypes.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>

struct BDRequest
{
    std::string method, path, query, body;          // path without the query
    std::map<std::string, std::string> headers;     // names in lower case
    std::shared_ptr<std::atomic<bool>> gone = std::make_shared<std::atomic<bool>>(false); // the program hung up
};

struct BDResponse
{
    int status = 200;
    std::string body;                               // JSON
    std::map<std::string, std::string> headers;
};

/// Answers one request. Call it once, from any thread, at any time: after stop() it does nothing.
using BDReply = std::function<void(BDResponse)>;

/// Listens on 127.0.0.1 only. It knows nothing about tokens or commands.
class BDHttpServer
{
public:
    /// Called on the server's own thread, so it should only pass the request on.
    using Handler = std::function<void(BDRequest, BDReply)>;

    static constexpr size_t MAX_BODY = 4 * 1024 * 1024;

    BDHttpServer();
    ~BDHttpServer();

    /// Takes the first free port. False: none was free.
    bool start(U16 first, U16 last, Handler handler);
    void stop();
    U16 port() const; // 0 when it isn't listening

private:
    struct Impl;
    std::shared_ptr<Impl> mImpl;
};

#endif // BD_HTTPSERVER_H
