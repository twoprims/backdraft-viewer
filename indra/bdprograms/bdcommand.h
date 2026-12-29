/**
 * @file bdcommand.h
 * @brief What a program can ask the viewer to do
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

#ifndef BD_COMMAND_H
#define BD_COMMAND_H

#include "bdaccess.h"

#include "llsd.h"

#include <stdexcept>

struct BDParam
{
    std::string name, type, description;    // type: "string", "integer", "number", "boolean" or "strings" (a list of them)
    bool required = false;
};

/// Who is asking.
struct BDContext
{
    std::string program;                    // what it calls itself: only for the log
    BDPermissions allowed;
    std::shared_ptr<std::atomic<bool>> gone;
};

/// A command failed for a reason worth telling the program.
struct BDError : std::runtime_error
{
    using std::runtime_error::runtime_error;
    /// `log`: what the log gets instead, when the error quotes text that doesn't belong there.
    BDError(const std::string& what, const std::string& log) : std::runtime_error(what), log(log) {}
    std::string log;
};

struct BDCommand
{
    std::string name;
    BDPermission permission;
    std::string description;
    std::vector<BDParam> params;
    /// Runs in a coroutine on the main loop, so it may wait. Returns the answer's fields; "said" also goes in the log.
    std::function<LLSD(const LLSD& args, const BDContext& context)> run;
    bool changes = false;                   // it does something, rather than only looking
    bool worldText = true;                  // its answer can hold text from other people and objects
    bool queued = true;                     // false: it only waits, so others needn't wait for it
    bool quiet = false;                     // true: only logged when it fails
    /// Says yes to what may go on while the person has it paused: only asking about something already begun.
    std::function<bool(const LLSD& args)> whilePaused;
};

#endif // BD_COMMAND_H
