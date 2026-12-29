/**
 * @file bdqueue.cpp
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

#include "linden_common.h"

#include "bdqueue.h"

namespace
{
const char PAUSED[] = "Paused in Backdraft.", STOPPED[] = "Stopped in Backdraft.", FULL[] = "Too many commands at once. Wait for some to finish.";
}

BDQueue::BDQueue(Launch launch, Log log) : mLaunch(std::move(launch)), mLog(std::move(log)) {}
BDQueue::~BDQueue() = default;

void BDQueue::add(const BDCommand& command, const LLSD& args, const BDContext& context, Done done)
{
    Job job{ command, args, context, std::move(done) };
    if (mStopped) return fail(job, STOPPED);
    if (mPaused && !(command.whilePaused && command.whilePaused(args))) return fail(job, PAUSED);
    if ((command.queued ? mWaiting.size() : mOutside) >= MOST) return fail(job, FULL);
    if (command.queued)
    {
        mWaiting.push_back(std::move(job));
        next();
        return;
    }
    ++mOutside;
    mLaunch([this, job, alive = std::weak_ptr<bool>(mAlive)]
    {
        if (alive.expired()) return;
        run(job);
        if (!alive.expired()) --mOutside;
    });
}

void BDQueue::next()
{
    if (mRunning) return;
    while (!mWaiting.empty() && *mWaiting.front().context.gone) mWaiting.pop_front();
    if (mWaiting.empty()) return;
    mRunning = true;
    Job job = std::move(mWaiting.front());
    mWaiting.pop_front();
    mLaunch([this, job, alive = std::weak_ptr<bool>(mAlive)]
    {
        if (alive.expired()) return;
        run(job);
        if (alive.expired()) return;
        mRunning = false;
        next();
    });
}

void BDQueue::run(const Job& job)
{
    std::weak_ptr<bool> alive = mAlive; // a command can take long enough for the avatar to log out
    LLSD answer;
    std::string log;
    int status = 200;
    try
    {
        answer = job.command.run(job.args, job.context);
        if (!answer.isMap()) answer = LLSD::emptyMap();
        answer["ok"] = true;
    }
    catch (const BDError& e)
    {
        status = 422;
        answer = LLSD().with("ok", false).with("error", e.what());
        log = e.log;
    }
    catch (const std::exception& e)
    {
        status = 500;
        answer = LLSD().with("ok", false).with("error", job.command.name + " failed: " + e.what());
    }
    catch (...)
    {
        status = 500;
        answer = LLSD().with("ok", false).with("error", job.command.name + " failed.");
    }
    if (alive.expired()) return;
    const bool ok = status == 200;
    if (!ok || !job.command.quiet) mLog(job.context, job.command.name, ok, ok ? (answer.has("said") ? answer["said"].asString() : "done") : log.empty() ? answer["error"].asString() : log);
    job.done(status, answer);
}

void BDQueue::fail(const Job& job, const std::string& why)
{
    mLog(job.context, job.command.name, false, why);
    job.done(422, LLSD().with("ok", false).with("error", why));
}

void BDQueue::refuseWaiting(const std::string& why)
{
    std::deque<Job> waiting;
    waiting.swap(mWaiting);
    for (const Job& job : waiting) fail(job, why);
}

void BDQueue::pause(bool on)
{
    mPaused = on;
    if (on) refuseWaiting(PAUSED);
}

void BDQueue::stop()
{
    mStopped = true;
    refuseWaiting(STOPPED);
}
