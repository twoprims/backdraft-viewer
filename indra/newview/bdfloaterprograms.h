/**
 * @file bdfloaterprograms.h
 * @brief Shows what programs do in the viewer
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

#ifndef BD_FLOATERPROGRAMS_H
#define BD_FLOATERPROGRAMS_H

#include "llfloater.h"

#include <boost/signals2.hpp>

class BDFloaterPrograms : public LLFloater
{
public:
    explicit BDFloaterPrograms(const LLSD& key) : LLFloater(key) {}
    bool postBuild() override;

private:
    void refreshLines();
    std::string mLast;
    size_t mShown = 0;
    boost::signals2::scoped_connection mConnection;
};

#endif // BD_FLOATERPROGRAMS_H
