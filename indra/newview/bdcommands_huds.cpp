/**
 * @file bdcommands_huds.cpp
 * @brief Programs: worn HUDs and looking at textures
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

#include "bdcommands.h"

#include "bdobjects.h"
#include "bdpictures.h"
#include "bdrules.h"

#include "llagentcamera.h"
#include "lldrawable.h"
#include "llinventorymodel.h"
#include "llselectmgr.h"
#include "lltoolgrab.h"
#include "llviewercamera.h"
#include "llviewerjointattachment.h"
#include "llviewerobject.h"
#include "llviewerwindow.h"
#include "llvoavatarself.h"
#include "rlvactions.h"

namespace
{
const BDParam HUD{ "hud", "string", "A worn HUD: its name, its item's path or UUID, or its object's UUID.", true };
const BDParam MAX_SIZE{ "max_size", "integer", "At most this many pixels on the longer side (default 512, at most 1024; at most 256 for what the avatar may not save)." };

struct Hud { LLUUID object; std::string name; };

Hud findHud(const std::string& wanted)
{
    BDCommands::mayLookInInventory();
    if (!isAgentAvatarValid()) throw BDError("The avatar isn't there yet. Try again in a moment.");
    std::vector<BDRules::Thing> huds;
    for (const auto& [number, point] : gAgentAvatarp->mAttachmentPoints)
    {
        if (!point || !point->getIsHUDAttachment()) continue;
        for (const auto& object : point->mAttachedObjects)
        {
            if (!object) continue;
            const LLViewerInventoryItem* item = gInventory.getItem(object->getAttachmentItemID());
            const std::string name = item ? item->getName() : object->getAttachmentItemName();
            if (LLUUID::validate(wanted) && (LLUUID(wanted) == object->getID() || LLUUID(wanted) == object->getAttachmentItemID())) return { object->getID(), name };
            huds.push_back({ object->getID(), name });
        }
    }
    if (wanted.find('/') != std::string::npos)
    {
        const LLUUID item = gInventory.getLinkedItemID(BDCommands::findInventory(wanted, false));
        const LLViewerObject* object = gAgentAvatarp->getWornAttachment(item);
        if (object && object->isHUDAttachment()) return { object->getID(), gInventory.getItem(item) ? gInventory.getItem(item)->getName() : "" };
        throw BDError("That isn't worn as a HUD now. `wearing` lists what is.");
    }
    const LLUUID id = BDRules::pick(huds, wanted, "worn HUD");
    return { id, std::find_if(huds.begin(), huds.end(), [&](const BDRules::Thing& one) { return one.id == id; })->name };
}

std::vector<LLUUID> partsOf(const LLUUID& hud)
{
    LLViewerObject* root = BDObjects::get(hud);
    std::vector<LLUUID> all{ hud };
    for (const auto& child : root->getChildren()) if (child && !child->isAvatar()) all.push_back(child->getID());
    return all;
}

LLViewerObject* partIn(const LLUUID& hud, const std::string& wanted)
{
    const LLUUID id = BDObjects::find(hud.asString(), wanted);
    LLViewerObject* part = BDObjects::get(id);
    if (part->getRootEdit()->getID() != hud) throw BDError("That isn't a part of this HUD.");
    return part;
}

struct Place { F32 across = 0, down = 0, width = 0, height = 0; bool on_screen = false; };

/// Where it is on the screen, from 0 to 1. A HUD's Y goes left and its Z up, and the screen is one high.
std::optional<Place> placeOf(LLViewerObject* part)
{
    if (part->mDrawable.isNull()) return std::nullopt;
    const F32 zoom = gAgentCamera.mHUDCurZoom, aspect = llmax(LLViewerCamera::getInstance()->getAspect(), 0.1f);
    const LLVector3 at = part->mDrawable->getWorldPosition(), size = part->getScale();
    const LLQuaternion turn = part->mDrawable->getWorldRotation();
    F32 wide = 0, high = 0;
    for (S32 axis = 0; axis < 3; ++axis)
    {
        LLVector3 edge;
        edge.mV[axis] = size.mV[axis];
        edge = edge * turn;
        wide += std::abs(edge.mV[VY]);
        high += std::abs(edge.mV[VZ]);
    }
    Place p{ 0.5f - at.mV[VY] * zoom / aspect, 0.5f - at.mV[VZ] * zoom, wide * zoom / aspect, high * zoom };
    p.on_screen = p.across + p.width / 2 > 0 && p.across - p.width / 2 < 1 && p.down + p.height / 2 > 0 && p.down - p.height / 2 < 1;
    return p;
}

bool isClear(LLViewerObject* part)
{
    for (U8 face = 0; face < part->getNumTEs(); ++face) if (const LLTextureEntry* te = part->getTE(face); te && te->getAlpha() > 0.01f) return false;
    return true;
}

/// Its faces with a picture of their own.
LLSD facesOf(LLViewerObject* part)
{
    LLSD faces = LLSD::emptyArray();
    for (U8 face = 0; face < part->getNumTEs(); ++face)
    {
        const LLTextureEntry* te = part->getTE(face);
        if (te && te->getAlpha() > 0.01f && (te->getGLTFRenderMaterial() || (te->getID().notNull() && te->getID() != IMG_WHITE))) faces.append(static_cast<S32>(face));
    }
    return faces;
}

LLSD hudParts(const LLSD& args)
{
    const Hud hud = findHud(args["hud"].asString());
    const std::vector<LLUUID> ids = partsOf(hud.object);
    BDObjects::ask(ids, 8.f);
    LLViewerObject* root = BDObjects::get(hud.object); // the names may have taken a while
    struct Row { F32 down, across; LLSD part; };
    std::vector<Row> shown, others;
    for (const LLUUID& id : ids)
    {
        LLViewerObject* part = gObjectList.findObject(id);
        if (!part || part->isDead()) continue;
        LLSD a = LLSD().with("part", id).with("number", BDObjects::linkNumber(part)).with("touch", part->flagHandleTouch() || root->flagHandleTouch());
        if (const BDObjects::Properties* p = BDObjects::properties(id))
        {
            a["name"] = p->name;
            if (!p->description.empty() && p->description != "(No Description)") a["description"] = p->description;
        }
        if (!part->mHudText.empty() && RlvActions::canShowHoverText(part)) a["hover_text"] = part->mHudText;
        if (isClear(part)) a["clear"] = true;
        a["faces"] = facesOf(part);
        const auto place = placeOf(part);
        if (place)
        {
            a["across"] = ll_round(place->across, 0.001f);
            a["down"] = ll_round(place->down, 0.001f);
            a["width"] = ll_round(place->width, 0.001f);
            a["height"] = ll_round(place->height, 0.001f);
        }
        if (!place || !place->on_screen) a["off_screen"] = true;
        (place && place->on_screen ? shown : others).push_back({ place ? place->down : 0.f, place ? place->across : 0.f, a });
    }
    // As one reads: by rows, then from left to right
    std::sort(shown.begin(), shown.end(), [](const Row& a, const Row& b)
    {
        const S32 x = ll_round(a.down / 0.04f), y = ll_round(b.down / 0.04f);
        return x != y ? x < y : a.across < b.across;
    });
    LLSD parts = LLSD::emptyArray();
    for (const auto* rows : { &shown, &others }) for (const Row& row : *rows) parts.append(row.part);
    LLSD a = LLSD().with("hud", hud.name).with("hud_id", hud.object).with("parts", parts);
    if (!RlvActions::canTouch(root)) a["touch_blocked"] = "RLV doesn't allow touching it.";
    return a;
}

const LLTextureEntry* faceOf(LLViewerObject* part, S32 face)
{
    const LLTextureEntry* te = face >= 0 && face < part->getNumTEs() ? part->getTE(static_cast<U8>(face)) : nullptr;
    if (!te) throw BDError("It has the faces 0 to " + std::to_string(part->getNumTEs() - 1) + ".");
    return te;
}

/// How its picture lies there: a material's own, or the plain texture's.
BDRules::Laid laidOn(const LLTextureEntry* te)
{
    if (const LLGLTFMaterial* material = te->getGLTFRenderMaterial())
    {
        const auto& how = material->mTextureTransform[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR];
        if (how.mOffset != LLVector2(0.f, 0.f) || how.mScale != LLVector2(1.f, 1.f) || how.mRotation != 0.f) throw BDError("That face's material is moved, turned or repeated, so a place in its picture can't be told. Give s and t.");
        return {};
    }
    if (te->getTexGen() != LLTextureEntry::TEX_GEN_DEFAULT) throw BDError("That face's picture lies on it by its size, so a place in it can't be told. Give s and t.");
    BDRules::Laid laid;
    F32 a = 0, b = 0;
    te->getScale(&a, &b);
    laid.repeat_s = a;
    laid.repeat_t = b;
    te->getOffset(&a, &b);
    laid.offset_s = a;
    laid.offset_t = b;
    laid.angle = te->getRotation();
    return laid;
}

LLSD touchHud(const LLSD& args)
{
    const bool spot = args.has("s") || args.has("t"), in_picture = args.has("picture_x") || args.has("picture_y");
    if (args.has("face") != (spot || in_picture)) throw BDError("A place on a face needs `face` with either s and t or picture_x and picture_y.");
    if ((spot && in_picture) || (spot && !(args.has("s") && args.has("t"))) || (in_picture && !(args.has("picture_x") && args.has("picture_y")))) throw BDError("Give either s and t, or picture_x and picture_y.");
    for (const char* one : { "s", "t", "picture_x", "picture_y" }) if (args.has(one) && !(args[one].asReal() >= 0 && args[one].asReal() <= 1)) throw BDError("`" + std::string(one) + "` goes from 0 to 1.");
    const Hud hud = findHud(args["hud"].asString());
    BDObjects::ask(partsOf(hud.object), 8.f); // finding a part by its name needs them
    LLViewerObject* part = partIn(hud.object, args["part"].asString());
    BDCommands::mustBeOn(); // a touch can make a script pay
    if (!part->isHUDAttachment()) throw BDError("It isn't worn as a HUD any more.");
    if (!RlvActions::canTouch(part)) throw BDError("RLV doesn't allow touching it.");
    if (!part->flagHandleTouch() && !part->getRootEdit()->flagHandleTouch()) throw BDError("Nothing in it answers a touch.");
    LLPickInfo pick; // the middle of the part, unless a place is given
    if (part->mDrawable.notNull()) pick.mIntersection = part->mDrawable->getWorldPosition();
    if (args.has("face"))
    {
        const S32 face = args["face"].asInteger();
        const LLTextureEntry* te = faceOf(part, face);
        std::pair<F64, F64> at{ args["s"].asReal(), args["t"].asReal() };
        if (in_picture)
        {
            const auto found = BDRules::toFace(laidOn(te), args["picture_x"].asReal(), 1.0 - args["picture_y"].asReal());
            if (!found) throw BDError("The face doesn't show that place of its picture.");
            at = *found;
        }
        // What scripts read is by the plain texture's place, whatever is drawn over it
        BDRules::Laid laid;
        const bool by_size = te->getTexGen() != LLTextureEntry::TEX_GEN_DEFAULT;
        if (!by_size)
        {
            F32 a = 0, b = 0;
            te->getScale(&a, &b);
            laid.repeat_s = a; laid.repeat_t = b;
            te->getOffset(&a, &b);
            laid.offset_s = a; laid.offset_t = b;
            laid.angle = te->getRotation();
        }
        auto uv = BDRules::toPicture(laid, at.first, at.second);
        if (by_size) uv = { -1.0, -1.0 }; // it can't be told here, and that is how scripts see that: TOUCH_INVALID_TEXCOORD
        pick.mObjectFace = face;
        pick.mSTCoords.set(static_cast<F32>(at.first), static_cast<F32>(at.second));
        pick.mUVCoords.set(static_cast<F32>(uv.first), static_cast<F32>(uv.second));
        pick.mNormal.set(-1.f, 0.f, 0.f); // towards the eye
    }
    send_ObjectGrab_message(part, pick, LLVector3::zero);
    send_ObjectDeGrab_message(part, pick);
    const BDObjects::Properties* p = BDObjects::properties(part->getID());
    LLSD a = LLSD().with("part", part->getID()).with("said", "touched \"" + (p ? p->name : part->getID().asString()) + "\" of \"" + hud.name + "\"");
    if (args.has("face")) a["at"] = LLSD().with("face", pick.mObjectFace).with("s", ll_round(pick.mSTCoords.mV[0], 0.001f)).with("t", ll_round(pick.mSTCoords.mV[1], 0.001f));
    const auto place = placeOf(part);
    if (!place || !place->on_screen) a["off_screen"] = true;
    return a;
}

LLSD viewHudFace(const LLSD& args)
{
    const Hud hud = findHud(args["hud"].asString());
    BDObjects::ask(partsOf(hud.object), 8.f);
    LLViewerObject* part = partIn(hud.object, args["part"].asString());
    const S32 face = args["face"].asInteger();
    const LLTextureEntry* te = faceOf(part, face);
    const LLGLTFMaterial* material = te->getGLTFRenderMaterial();
    const LLUUID texture = material && material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR].notNull() ? material->mTextureId[LLGLTFMaterial::GLTF_TEXTURE_INFO_BASE_COLOR] : te->getID();
    const bool clear = te->getAlpha() <= 0.01f;
    LLSD a = BDPictures::picture(texture, args["max_size"].asInteger(), false); // nobody knows whose picture it is
    a["hud"] = hud.name;
    a["face"] = face;
    if (clear) a["clear"] = true;
    return a;
}

LLSD viewTexture(const LLSD& args)
{
    const LLUUID id = gInventory.getLinkedItemID(BDCommands::findInventory(args["item"].asString(), false));
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item) throw BDError("The item is gone.");
    if (item->getType() != LLAssetType::AT_TEXTURE) throw BDError("\"" + item->getName() + "\" isn't a texture or snapshot.");
    const std::string name = item->getName();
    return BDPictures::picture(item->getAssetUUID(), args["max_size"].asInteger(), BDPictures::maySave(item)).with("name", name).with("id", id);
}

LLSD viewObjectTexture(const LLSD& args)
{
    const LLUUID prim = BDObjects::find(args["object"].asString(), args["prim"].asString());
    BDObjects::refreshContents(prim);
    const LLPointer<LLViewerInventoryItem> item = BDObjects::item(prim, args["item"].asString());
    if (item->getType() != LLAssetType::AT_TEXTURE) throw BDError("\"" + item->getName() + "\" isn't a texture or snapshot.");
    return BDPictures::picture(item->getAssetUUID(), args["max_size"].asInteger(), BDPictures::maySave(item)).with("name", item->getName()).with("prim", prim);
}
}

std::vector<BDCommand> BDCommands::huds()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission == BDPermission::Move;
        c.worldText = true;
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission SEE = BDPermission::SeeInventory;
    return {
        make("hud_parts", SEE, "The parts of a worn HUD, as one reads them on the screen: name, number, place (across and down, 0 to 1 from the top left; width and height), whether they answer a touch, hover text and the faces with something on them. off_screen: HUDs hide menus that way. clear: an unseen button.", { HUD }, hudParts),
        make("touch_hud", BDPermission::Move, "Touches a part of a worn HUD, in the middle or at a place on one of its faces: s and t (across and up the face, as scripts read a touch), or picture_x and picture_y (from the left and the top of its picture, as view_hud_face shows it). A menu it opens comes as a prompt.", {
            HUD, { "part", "string", "From hud_parts: UUID, number or exact name.", true }, { "face", "integer", "The face, for a place on it." }, { "s", "number", "0 to 1." }, { "t", "number", "0 to 1." }, { "picture_x", "number", "0 to 1." }, { "picture_y", "number", "0 to 1." } }, touchHud),
        make("view_hud_face", SEE, "The picture on one face of a worn HUD's part, to find a button painted on it. At most 256 pixels.", { HUD, { "part", "string", "From hud_parts: UUID, number or exact name.", true }, { "face", "integer", "The face.", true }, { "max_size", "integer", "At most this many pixels on the longer side (16 to 256)." } }, viewHudFace),
        make("view_texture", SEE, "A texture or snapshot in the inventory as a picture. `size` is how large it really is.", { { "item", "string", "Its path or UUID.", true }, MAX_SIZE }, viewTexture),
        make("view_object_texture", SEE, "The same for a texture or snapshot inside an object.", { { "object", "string", "The object: its UUID, or its exact name if only one nearby has it.", true }, { "prim", "string", "One of its linked prims: UUID, link number (1 is the root) or exact name. Left out: the object itself." }, { "item", "string", "The texture inside: UUID or exact name.", true }, MAX_SIZE }, viewObjectTexture),
    };
}
