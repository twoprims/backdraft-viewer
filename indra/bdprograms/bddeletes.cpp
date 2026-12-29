/**
 * @file bddeletes.cpp
 * @brief What programs ask to delete from objects, and what the person answered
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

#include "bddeletes.h"

#include "bdcommand.h"

#include <algorithm>
#include <map>

namespace
{
constexpr size_t KEPT = 20;

std::map<LLUUID, std::string> stamps(const std::vector<BDDeletes::Item>& items)
{
    std::map<LLUUID, std::string> all;
    for (const auto& item : items) all[item.id] = item.stamp;
    return all;
}
}

BDDeletes::Request* BDDeletes::find(S32 number)
{
    auto it = std::find_if(mRequests.begin(), mRequests.end(), [number](const Request& one) { return one.number == number; });
    return it == mRequests.end() ? nullptr : &*it;
}

const BDDeletes::Request& BDDeletes::get(S32 number) const
{
    if (const Request* one = const_cast<BDDeletes*>(this)->find(number)) return *one;
    throw BDError("There is no delete request " + std::to_string(number) + ".");
}

const BDDeletes::Request* BDDeletes::open() const
{
    for (const Request& one : mRequests)
    {
        if (one.isOpen()) return &one;
    }
    return nullptr;
}

S32 BDDeletes::ask(const LLUUID& root, const LLUUID& prim, const std::string& object_name, const std::vector<Item>& items, F64 now)
{
    if (items.empty()) throw BDError("Name the items to delete, by UUID.");
    if (items.size() > MOST_ITEMS) throw BDError("That is " + std::to_string(items.size()) + " items. At most " + std::to_string(MOST_ITEMS) + " at a time, so that a person can check them.");
    for (const Request& one : mRequests)
    {
        if (!one.isOpen()) continue;
        if (one.prim == prim && stamps(one.items) == stamps(items)) return one.number;
        throw BDError("Another delete box is open (request " + std::to_string(one.number) + "). One at a time.");
    }
    Request request;
    request.number = ++mLast;
    request.root = root;
    request.prim = prim;
    request.object_name = object_name;
    request.items = items;
    request.asked = now;
    mRequests.push_back(request);
    if (mRequests.size() > KEPT) mRequests.pop_front();
    return mLast;
}

void BDDeletes::shown(S32 number, F64 now)
{
    Request* one = find(number);
    if (one && !one->shown) one->shown = now;
}

bool BDDeletes::mayClick(S32 number, F64 now) const
{
    const Request* one = const_cast<BDDeletes*>(this)->find(number);
    return one && one->state == State::Asked && one->shown && now - one->shown >= TOO_SOON;
}

bool BDDeletes::answer(S32 number, bool yes, F64 now)
{
    Request* one = find(number);
    if (!one || one->state != State::Asked || (yes && !mayClick(number, now))) return false;
    one->state = yes ? State::Deleting : State::Kept;
    return true;
}

void BDDeletes::tick(F64 now)
{
    for (Request& one : mRequests)
    {
        if (one.state == State::Asked && now - one.asked >= OPEN_FOR) one.state = State::Late;
    }
}

void BDDeletes::stop()
{
    for (Request& one : mRequests)
    {
        if (one.isOpen()) one.state = State::Stopped;
    }
}

std::string BDDeletes::changed(S32 number, const std::vector<Item>& inside) const
{
    const auto now = stamps(inside);
    for (const Item& item : get(number).items)
    {
        auto it = now.find(item.id);
        if (it == now.end()) return "\"" + item.name + "\" is no longer inside";
        if (it->second != item.stamp) return "\"" + item.name + "\" has changed since the box opened";
    }
    return "";
}

void BDDeletes::finish(S32 number, bool ok, const std::string& said, bool sent)
{
    Request* one = find(number);
    if (!one || one->state != State::Deleting) return;
    one->state = ok ? State::Deleted : State::Failed;
    one->said = said;
    one->sent = sent;
}

void BDDeletes::refuseChange(const LLUUID& root) const
{
    for (const Request& one : mRequests)
    {
        if (one.isOpen() && one.root == root) throw BDError("A delete box about this object is open (request " + std::to_string(one.number) + "). Wait for the person's answer.");
    }
}
