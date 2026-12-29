/**
 * @file bdprotocol.h
 * @brief Turns web requests into commands, as plain JSON or MCP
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

#ifndef BD_PROTOCOL_H
#define BD_PROTOCOL_H

#include "bdqueue.h"

class BDProtocol
{
public:
    BDProtocol(BDQueue& queue, std::string avatar, std::string app);

    void add(BDCommand command);
    std::vector<std::string> names() const;

    /// The request has been let in already (BDAccess::refuse).
    void handle(const BDRequest& request, const BDPermissions& allowed, BDReply reply);

private:
    const BDCommand* find(const std::string& name) const;
    void call(const std::string& name, const LLSD& args, const BDContext& context, BDQueue::Done done);
    void mcp(const BDRequest& request, const BDContext& context, BDReply reply);

    BDQueue& mQueue;
    std::string mAvatar, mApp;
    std::vector<BDCommand> mCommands;
};

#endif // BD_PROTOCOL_H
