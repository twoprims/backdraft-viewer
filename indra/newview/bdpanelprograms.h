/**
 * @file bdpanelprograms.h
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

#ifndef BD_PANELPROGRAMS_H
#define BD_PANELPROGRAMS_H

#include "llpanel.h"

#include <boost/signals2.hpp>

/// What it changes counts at once: the token and the switch can't wait for OK or be taken back by Cancel.
class BDPanelPrograms : public LLPanel
{
public:
    bool postBuild() override;
    void onVisibilityChange(bool visible) override;

private:
    void refreshState();
    void onNewToken();
    void onCopy();
    void forgetToken();

    std::string mToken; // only while it is shown
    boost::signals2::scoped_connection mConnection;
};

#endif // BD_PANELPROGRAMS_H
