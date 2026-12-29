/**
 * @file bdprograms.cpp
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

#include "llviewerprecompiledheaders.h"

#include "bdprograms.h"

#include "bdcommands.h"
#include "bdgroups.h"
#include "bdnews.h"
#include "bdobjects.h"

#include "llagent.h"
#include "llagentui.h"
#include "llchat.h"
#include "llimview.h"
#include "llcoros.h"
#include "lldir.h"
#include "llfile.h"
#include "llprocess.h"
#include "llversioninfo.h"
#include "llviewercontrol.h"
#include "rlvactions.h"
#include "workqueue.h"

#include <boost/json.hpp>

namespace
{
constexpr U16 FIRST_PORT = 47274, LAST_PORT = 47283;
constexpr size_t MOST_LINES = 500;
constexpr S32 LOG_SIZE = 5 * 1024 * 1024;

std::string accountFile(const std::string& name) { return gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, name); }
}

BDPrograms::BDPrograms() = default;
BDPrograms::~BDPrograms() = default;
void BDPrograms::cleanupSingleton() { stop(); }

void BDPrograms::onLogin() { BDPrograms::instance().start(); }

void BDPrograms::onLogout()
{
    if (BDPrograms::instanceExists()) BDPrograms::instance().stop();
}

bool BDPrograms::isEnabled() const { return gSavedPerAccountSettings.getBOOL("BDProgramsEnabled"); }

void BDPrograms::setEnabled(bool on)
{
    gSavedPerAccountSettings.setBOOL("BDProgramsEnabled", on);
    if (on) start();
    else stop();
}

std::string BDPrograms::makeToken()
{
    std::string token = BDAccess::newToken();
    gSavedPerAccountSettings.setString("BDProgramsFingerprint", token.empty() ? "" : BDAccess::fingerprint(token));
    stop(); // what the old token asked for ends with it
    start();
    return token;
}

BDPermissions BDPrograms::allowed() const { return BDAccess::fromText(gSavedPerAccountSettings.getString("BDProgramsPermissions")); }

void BDPrograms::allow(BDPermission permission, bool on)
{
    BDPermissions all = allowed();
    if (on) all.insert(permission);
    else all.erase(permission);
    gSavedPerAccountSettings.setString("BDProgramsPermissions", BDAccess::toText(all));
}

std::string BDPrograms::address() const { return "http://127.0.0.1:" + std::to_string(mServer.port() ? mServer.port() : FIRST_PORT) + "/mcp"; }

std::string BDPrograms::accessFile() const { return accountFile("program_access.json"); }

void BDPrograms::start()
{
    if (mState == State::On) return;
    mState = State::Off;
    if (isEnabled())
    {
        if (gSavedPerAccountSettings.getString("BDProgramsFingerprint").empty())
        {
            mState = State::NoToken;
        }
        else
        {
            const U32 session = ++mSession;
            auto work = LL::WorkQueue::getInstance("mainloop");
            // post, not postToMainLoop: that one gives up when the queue is busy for an instant
            const bool listening = work && mServer.start(FIRST_PORT, LAST_PORT, [session, weak = std::weak_ptr<LL::WorkQueue>(work)](BDRequest request, BDReply reply)
            {
                if (auto queue = weak.lock())
                {
                    queue->post([session, request, reply]
                    {
                        if (BDPrograms::instanceExists() && BDPrograms::instance().mSession == session) BDPrograms::instance().onRequest(request, reply);
                    });
                }
            });
            mState = listening ? State::On : State::NoPort;
        }
    }
    if (mState == State::On)
    {
        std::string avatar;
        LLAgentUI::buildFullname(avatar);
        mEvents = std::make_shared<BDEvents>();
        mQueue = std::make_unique<BDQueue>(
            [](std::function<void()> run)
            {
                LLCoros::instance().launch("BDProgram", [run]
                {
                    run();
                    if (BDPrograms::instanceExists()) BDPrograms::instance().mChanged(); // nothing may be working any more
                });
                BDPrograms::instance().mChanged();
            },
            [this](const BDContext& context, const std::string& command, bool ok, const std::string& text) { log(context.program, command, ok, text); });
        mProtocol = std::make_unique<BDProtocol>(*mQueue, avatar, "Backdraft " + LLVersionInfo::instance().getVersion());
        addCommands();
        mNews = std::make_unique<BDNews>([this](const std::string& type, BDPermission permission, const LLSD& data) { addEvent(type, permission, data); });
        mMessages = LLIMModel::instance().addNewMsgCallback([](const LLSD& message)
        {
            BDCommands::heardIM(message, [](const std::string& type, BDPermission permission, const LLSD& data) { BDPrograms::instance().addEvent(type, permission, data); });
        });

        // So that a program can find the port. The token is not in it.
        llofstream file(accessFile().c_str());
        file << boost::json::serialize(boost::json::object{ { "address", address() }, { "port", mServer.port() } }) << std::endl;
        LL_INFOS("Programs") << "Programs may use the viewer, on port " << mServer.port() << LL_ENDL;
    }
    mChanged();
}

void BDPrograms::stop()
{
    if (mState == State::On)
    {
        ++mSession;
        BDCommands::stopChanges();
        mQueue->stop();
        mServer.stop();
        mNews.reset();
        mProtocol.reset();
        mQueue.reset();
        mEvents.reset();
        mMessages.disconnect();
        BDCommands::forgetChat();
        BDGroups::forget();
        BDObjects::forget();
        LLFile::remove(accessFile());
        LL_INFOS("Programs") << "Programs can no longer use the viewer" << LL_ENDL;
    }
    mState = State::Off;
    mChanged();
}

void BDPrograms::pause(bool on)
{
    if (mQueue) mQueue->pause(on);
    mChanged();
}

void BDPrograms::onRequest(const BDRequest& request, const BDReply& reply)
{
    if (auto no = BDAccess::refuse(request, gSavedPerAccountSettings.getString("BDProgramsFingerprint"), mServer.port())) return reply(*no);
    mProtocol->handle(request, allowed(), reply);
}

void BDPrograms::add(BDCommand command)
{
    if (!BDAccess::mayExist(command.name))
    {
        LL_WARNS("Programs") << "Not on the list of commands: " << command.name << LL_ENDL;
        return;
    }
    mProtocol->add(std::move(command));
}

void BDPrograms::addCommands()
{
    for (const auto& group : { BDCommands::status(mEvents), BDCommands::chat(), BDCommands::people(), BDCommands::profiles(), BDCommands::groups(), BDCommands::moving(), BDCommands::places(), BDCommands::land(), BDCommands::huds(), BDCommands::sets(), BDCommands::objects(), BDCommands::building(), BDCommands::uploading(), BDCommands::inventory(), BDCommands::filing(), BDCommands::wearing(),
                               BDCommands::prompts([this](const std::string& type, BDPermission permission, const LLSD& data) { addEvent(type, permission, data); }), BDCommands::changes() })
    {
        for (const BDCommand& command : group) add(command);
    }
}

void BDPrograms::addEvent(const std::string& type, BDPermission permission, const LLSD& data)
{
    if (mEvents) mEvents->add(type, permission, data);
}

void BDPrograms::onChat(const LLChat& chat)
{
    if (!BDPrograms::instanceExists() || BDPrograms::instance().mState != State::On) return;
    BDCommands::heard(chat, [](const std::string& type, BDPermission permission, const LLSD& data) { BDPrograms::instance().addEvent(type, permission, data); });
}

void BDPrograms::onAlert(const std::string& text)
{
    if (!BDPrograms::instanceExists() || BDPrograms::instance().mState != State::On || text.empty()) return;
    BDPrograms::instance().addEvent("alert", BDPermission::Read, LLSD().with("text", text[0] == '/' ? text.substr(1) : text));
}

void BDPrograms::log(const std::string& program, const std::string& command, bool ok, const std::string& text)
{
    const LLDate now = LLDate::now();
    const Line line{ now.toLocalDateString("%H:%M:%S"), BDAccess::logLine(program), command, BDAccess::logLine(text), ok };
    mLines.push_back(line);
    if (mLines.size() > MOST_LINES) mLines.pop_front();

    const std::string name = accountFile("program_activity.log");
    llstat info;
    if (LLFile::stat(name, &info) == 0 && info.st_size > LOG_SIZE)
    {
        LLFile::remove(name + ".old", ENOENT);
        LLFile::rename(name, name + ".old");
    }
    llofstream file(name.c_str(), std::ios::out | std::ios::app);
    file << now.asString() << '\t' << line.program << '\t' << line.command << '\t' << (ok ? "" : "failed: ") << line.text << std::endl;
    mChanged();
}
