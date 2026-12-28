/**
 * @file bdqueue.h
 * @brief Runs commands one at a time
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

#ifndef BD_QUEUE_H
#define BD_QUEUE_H

#include "bdcommand.h"

#include <deque>

/// Everything here happens on the main loop.
class BDQueue
{
public:
    using Launch = std::function<void(std::function<void()>)>; // starts a coroutine
    using Done = std::function<void(int status, LLSD answer)>;
    using Log = std::function<void(const BDContext& context, const std::string& command, bool ok, const std::string& text)>;

    static constexpr size_t MOST = 20; // waiting for their turn, and also at once outside the queue

    BDQueue(Launch launch, Log log);
    ~BDQueue();

    void add(const BDCommand& command, const LLSD& args, const BDContext& context, Done done);
    /// Refuses commands, also those that wait for their turn. The one that is running finishes.
    void pause(bool on);
    bool isPaused() const { return mPaused; }
    bool isWorking() const { return mRunning; }
    /// As pause, for good.
    void stop();

private:
    struct Job { BDCommand command; LLSD args; BDContext context; Done done; };
    void next();
    void run(const Job& job);
    void fail(const Job& job, const std::string& why);
    void refuseWaiting(const std::string& why);

    Launch mLaunch;
    Log mLog;
    std::deque<Job> mWaiting;
    bool mPaused = false, mStopped = false, mRunning = false;
    size_t mOutside = 0;
    std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
};

#endif // BD_QUEUE_H
