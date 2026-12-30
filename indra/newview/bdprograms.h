/**
 * @file bdprograms.h
 * @brief Lets programs on this computer use the viewer, within fixed limits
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

#ifndef BD_PROGRAMS_H
#define BD_PROGRAMS_H

#include "bdevents.h"
#include "bdprotocol.h"

#include "llsingleton.h"

#include <boost/signals2.hpp>

class LLChat;

/// Off unless the avatar's settings say otherwise. Everything here happens on the main loop.
class BDPrograms : public LLSingleton<BDPrograms>
{
    LLSINGLETON(BDPrograms);
    ~BDPrograms();
    void cleanupSingleton() override;

public:
    enum class State { Off, NoToken, NoPort, On };
    struct Line { std::string time, program, command, text; bool ok; };

    static void onLogin();
    static void onLogout();
    static void onChat(const LLChat& chat);

    void setEnabled(bool on);               // saved for this avatar
    bool isEnabled() const;
    /// Makes the old token useless. This is the only time the token can be seen.
    std::string makeToken();
    BDPermissions allowed() const;
    void allow(BDPermission permission, bool on);

    State state() const { return mState; }
    std::string address() const;
    void pause(bool on);
    bool isPaused() const { return mQueue && mQueue->isPaused(); }
    bool isWorking() const { return mQueue && mQueue->isWorking(); }

    const std::deque<Line>& lines() const { return mLines; }
    void log(const std::string& program, const std::string& command, bool ok, const std::string& text);

    void addEvent(const std::string& type, BDPermission permission, const LLSD& data);
    S32 lastEvent() const { return mEvents ? mEvents->last() : 0; }
    /// What Second Life itself said after that event.
    std::vector<std::string> alertsAfter(S32 event) const { return mEvents ? mEvents->texts("alert", event) : std::vector<std::string>(); }
    /// What Second Life itself tells the person. From the viewer's message handler.
    static void onAlert(const std::string& text);

    /// Something the icon, the window or Preferences show has changed.
    boost::signals2::connection onChange(std::function<void()> changed) { return mChanged.connect(changed); }

private:
    void start();
    void stop();
    void onRequest(const BDRequest& request, const BDReply& reply);
    void add(BDCommand command);
    void addCommands();
    std::string accessFile() const;

    std::unique_ptr<BDQueue> mQueue;
    boost::signals2::scoped_connection mMessages;
    std::unique_ptr<BDProtocol> mProtocol;
    std::shared_ptr<BDEvents> mEvents;
    std::unique_ptr<class BDNews> mNews;
    BDHttpServer mServer;
    U32 mSession = 0;                       // requests from before a stop belong to nobody
    State mState = State::Off;
    std::deque<Line> mLines;
    boost::signals2::signal<void()> mChanged;
};

#endif // BD_PROGRAMS_H
