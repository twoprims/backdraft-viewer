/**
 * @file bdpanelprograms.cpp
 * @brief Preferences for programs that use the viewer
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

#include "bdpanelprograms.h"

#include "bdprograms.h"

#include "llclipboard.h"
#include "llfloaterreg.h"
#include "lllineeditor.h"
#include "llstartup.h"
#include "lltextbox.h"

static LLPanelInjector<BDPanelPrograms> t_bd_panel_programs("bd_panel_programs");

namespace
{
std::string boxName(const BDAccess::Name& name) { return "allow_" + name.id; }
}

bool BDPanelPrograms::postBuild()
{
    getChild<LLUICtrl>("programs_enabled")->setCommitCallback([](LLUICtrl*, const LLSD& value) { BDPrograms::instance().setEnabled(value.asBoolean()); });
    getChild<LLUICtrl>("new_token_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onNewToken(); });
    getChild<LLUICtrl>("copy_token_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onCopy(); });
    getChild<LLUICtrl>("activity_btn")->setCommitCallback([](LLUICtrl*, const LLSD&) { LLFloaterReg::showInstance("bd_programs"); });
    for (const BDAccess::Name& name : BDAccess::names())
    {
        getChild<LLUICtrl>(boxName(name))->setCommitCallback([p = name.permission](LLUICtrl*, const LLSD& value) { BDPrograms::instance().allow(p, value.asBoolean()); });
    }
    mConnection = BDPrograms::instance().onChange([this] { refreshState(); });
    refreshState();
    return LLPanel::postBuild();
}

void BDPanelPrograms::onVisibilityChange(bool visible)
{
    if (visible) refreshState();
    else forgetToken();
    LLPanel::onVisibilityChange(visible);
}

void BDPanelPrograms::refreshState()
{
    BDPrograms& programs = BDPrograms::instance();
    const bool online = LLStartUp::getStartupState() == STATE_STARTED;
    getChild<LLUICtrl>("programs_enabled")->setValue(online && programs.isEnabled());
    getChild<LLUICtrl>("programs_enabled")->setEnabled(online);
    getChild<LLUICtrl>("new_token_btn")->setEnabled(online);
    const BDPermissions allowed = online ? programs.allowed() : BDPermissions();
    for (const BDAccess::Name& name : BDAccess::names())
    {
        const bool later = name.permission == BDPermission::SendChat || name.permission == BDPermission::Upload; // nothing uses these yet
        getChild<LLUICtrl>(boxName(name))->setEnabled(online && !later);
        getChild<LLUICtrl>(boxName(name))->setValue(!later && allowed.count(name.permission) > 0);
    }
    std::string state = "off";
    if (!online) state = "offline";
    else if (programs.state() == BDPrograms::State::On) state = "on";
    else if (programs.state() == BDPrograms::State::NoToken) state = "no_token";
    else if (programs.state() == BDPrograms::State::NoPort) state = "no_port";
    LLStringUtil::format_map_t args;
    args["[ADDRESS]"] = programs.address();
    getChild<LLTextBox>("state_text")->setText(getString(state, args));
    getChild<LLUICtrl>("token")->setVisible(!mToken.empty());
    getChild<LLUICtrl>("copy_token_btn")->setVisible(!mToken.empty());
    getChild<LLUICtrl>("token_text")->setVisible(!mToken.empty());
}

void BDPanelPrograms::onNewToken()
{
    mToken = BDPrograms::instance().makeToken();
    getChild<LLLineEditor>("token")->setText(mToken);
    refreshState();
}

void BDPanelPrograms::onCopy()
{
    const LLWString text = utf8str_to_wstring(mToken);
    LLClipboard::instance().copyToClipboard(text, 0, static_cast<S32>(text.size()));
}

void BDPanelPrograms::forgetToken()
{
    if (mToken.empty()) return;
    std::fill(mToken.begin(), mToken.end(), 'x');
    mToken.clear();
    getChild<LLLineEditor>("token")->setText(LLStringUtil::null);
}
