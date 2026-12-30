/**
 * @file bdevents.h
 * @brief What happened in-world, numbered, for programs that follow along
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

#ifndef BD_EVENTS_H
#define BD_EVENTS_H

#include "bdcommand.h"

#include <deque>
#include <string>
#include <vector>

class BDEvents
{
public:
    static constexpr size_t KEPT = 500;
    static constexpr F64 LONGEST_WAIT = 50.0; // many programs wait a minute at most for an answer

    BDEvents();

    /// Only programs with this permission get to see it.
    void add(const std::string& type, BDPermission permission, LLSD data);
    S32 last() const { return mLast; }

    /// What the events of one type said after this number, oldest first. For the viewer itself: no permission is asked.
    std::vector<std::string> texts(const std::string& type, S32 after) const;

    /// The events command. sleep waits that many seconds and returns, in the viewer without stopping it.
    LLSD read(const LLSD& args, const BDContext& context, const std::function<void(F32)>& sleep) const;
    static BDCommand command(std::function<LLSD(const LLSD&, const BDContext&)> run);

private:
    struct Event { S32 number; std::string type; BDPermission permission; LLSD data; };
    std::deque<Event> mEvents;
    S32 mLast = 0;
    std::string mRun;
};

#endif // BD_EVENTS_H
