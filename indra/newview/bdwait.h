/**
 * @file bdwait.h
 * @brief Waiting in a command until something is so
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

#ifndef BD_WAIT_H
#define BD_WAIT_H

#include "lleventcoro.h"
#include "lltimer.h"

/// For commands, which run in coroutines. False: it wasn't so in time.
template <typename Ready> bool bdWaitFor(F32 seconds, Ready ready)
{
    const F64 end = LLTimer::getTotalSeconds() + seconds;
    while (!ready())
    {
        if (LLTimer::getTotalSeconds() > end) return false;
        llcoro::suspendUntilTimeout(0.1f);
    }
    return true;
}

#endif // BD_WAIT_H
