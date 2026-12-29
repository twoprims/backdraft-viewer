/**
 * @file bdaccess.h
 * @brief Who may use the viewer: tokens, permissions and where a request comes from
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

#ifndef BD_ACCESS_H
#define BD_ACCESS_H

#include "bdhttpserver.h"

#include <optional>
#include <set>
#include <vector>

enum class BDPermission { Read, ReadChat, SendChat, Prompts, Move, SeeInventory, Change, Upload, Social, Land };
using BDPermissions = std::set<BDPermission>;

namespace BDAccess
{
    struct Name { BDPermission permission; std::string id, label; };
    const std::vector<Name>& names();

    /// To and from a setting: ids with commas between them. Unknown ids are left out.
    std::string toText(const BDPermissions& permissions);
    BDPermissions fromText(const std::string& text);

    std::string newToken();                          // empty when no random bytes could be had
    std::string fingerprint(const std::string& token);

    /// Every command there may ever be. A name that isn't here can't be added, whatever the code says.
    const std::vector<std::string>& commands();
    bool mayExist(const std::string& command);

    std::string logLine(const std::string& text);    // one line, at most 300 bytes

    std::string failBody(const std::string& error);  // {"ok":false,"error":...}

    /// Why this request isn't let in, or nothing when it is.
    std::optional<BDResponse> refuse(const BDRequest& request, const std::string& fingerprint, U16 port);
}

#endif // BD_ACCESS_H
