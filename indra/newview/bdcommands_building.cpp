/**
 * @file bdcommands_building.cpp
 * @brief Programs: building: moving, texturing, rezzing, taking and linking objects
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
#include "bdprograms.h"
#include "bdrules.h"
#include "bdwords.h"

#include "fscommon.h"
#include "llagent.h"
#include "llbbox.h"
#include "lleventcoro.h"
#include "llgltfmateriallist.h"
#include "llinventorydefines.h"
#include "llinventorymodel.h"
#include "llmaterial.h"
#include "llmaterialmgr.h"
#include "llselectmgr.h"
#include "lltooldraganddrop.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llvolumemessage.h"
#include "llvoavatarself.h"
#include "material_codes.h"
#include "message.h"
#include "rlvactions.h"
#include "rlvcommon.h"
#include "rlvhandler.h"

namespace
{
using Ids = std::vector<LLUUID>;

const BDParam OBJECT{ "object", "string", "The object: its UUID, or its exact name if only one nearby has it. What the avatar wears counts too.", true };
const char* PARTS = "Which linked parts: link numbers (\"2\", \"2,5-7\"; 1 is the root), one part's exact name, or its UUID. Left out: the whole object.";

std::string quoted(const std::string& name) { return "\"" + name + "\""; }
F64 now() { return LLTimer::getTotalSeconds(); }

bool soon(F64 seconds, const std::function<bool()>& done)
{
    const F64 start = now();
    while (!done())
    {
        if (now() - start > seconds) return false;
        llcoro::suspendUntilTimeout(0.25f);
    }
    return true;
}

std::string objectName(const LLUUID& id)
{
    const BDObjects::Properties* p = BDObjects::properties(id);
    return p && !p->name.empty() ? p->name : id.asString();
}

/// The root first, as link numbers count.
Ids allParts(const LLUUID& root)
{
    Ids all{ root };
    for (LLViewerObject* child : BDObjects::get(root)->getChildren()) if (!child->isAvatar()) all.push_back(child->getID());
    return all;
}

LLUUID rootOf(const LLSD& args) { return BDObjects::get(BDObjects::find(args["object"].asString()))->getRootEdit()->getID(); }

/// Empty: the whole object.
Ids partsOf(const LLUUID& root, const std::string& wanted)
{
    if (wanted.empty()) return {};
    if (wanted.find_first_not_of("0123456789,- ") != std::string::npos) return { BDObjects::find(root.asString(), wanted) };
    const Ids all = allParts(root);
    Ids some;
    for (S32 number : BDWords::numbers(wanted, 1, static_cast<S32>(all.size()), "linked part")) some.push_back(all[number - 1]);
    return some;
}

LLSD list(const LLVector3& v) { return llsd::array(ll_round(v.mV[VX], 0.001f), ll_round(v.mV[VY], 0.001f), ll_round(v.mV[VZ], 0.001f)); }

LLSD degrees(const LLQuaternion& q)
{
    LLVector3 v;
    q.getEulerAngles(&v.mV[VX], &v.mV[VY], &v.mV[VZ]);
    return list(v * RAD_TO_DEG);
}

/// Where it is and how big. A linked part's place is on its root, an attachment's on its point.
LLSD place(LLViewerObject* object)
{
    LLSD a = LLSD().with("rotation", degrees(object->getRotation())).with("size", list(object->getScale()));
    if (object->isAttachment() || !object->isRootEdit() || RlvActions::canShowLocation()) a["position"] = list(object->getPosition());
    return a;
}

LLSD summary(const LLUUID& root)
{
    LLViewerObject* object = BDObjects::get(root);
    LLSD a = place(object).with("id", root).with("name", objectName(root)).with("parts", static_cast<S32>(allParts(root).size()));
    if (object->isAttachment()) a["attached"] = true;
    return a;
}

LLSD objectParts(const LLSD& args)
{
    const LLUUID root = rootOf(args);
    const Ids all = allParts(root);
    Ids some = partsOf(root, args["prims"].asString());
    if (some.empty()) some = all;
    BDObjects::ask(all, 10.f);
    const bool faces = args.has("faces") ? args["faces"].asBoolean() : some.size() <= 10;
    if (!RlvActions::canEdit(BDObjects::get(root))) throw BDError("RLV doesn't allow looking at how it is built.");
    LLSD list_of = LLSD::emptyArray();
    for (const LLUUID& id : some)
    {
        LLViewerObject* prim = BDObjects::get(id);
        const BDObjects::Properties* p = BDObjects::properties(id);
        LLSD a = place(prim).with("link", BDObjects::linkNumber(prim)).with("id", id).with("name", p ? p->name : "").with("face_count", static_cast<S32>(prim->getNumTEs())).with("may_change", prim->permModify());
        if (faces)
        {
            // As the viewer's own windows: a texture's UUID is only for who has all rights to the object.
            constexpr U32 FULL = PERM_COPY | PERM_MODIFY | PERM_TRANSFER;
            const bool show = p && prim->permYouOwner() && !p->permissions.isGroupOwned() && (p->permissions.getMaskOwner() & p->permissions.getMaskBase() & FULL) == FULL;
            auto asset = [&](const LLUUID& one) { return show ? one.asString() : std::string("(not shown)"); };
            LLSD sides = LLSD::emptyArray();
            for (U8 i = 0; i < prim->getNumTEs(); ++i)
            {
                const LLTextureEntry* te = prim->getTE(i);
                if (!te) continue;
                const LLColor4U c(te->getColor());
                LLSD f = LLSD().with("face", static_cast<S32>(i)).with("texture", te->getID() == IMG_WHITE ? "blank" : asset(te->getID()))
                    .with("color", BDWords::colorText({ c.mV[VRED], c.mV[VGREEN], c.mV[VBLUE] })).with("transparency", ll_round((1.f - te->getColor().mV[VALPHA]) * 100.f, 0.1f));
                if (prim->getRenderMaterialID(i).notNull()) f["material"] = asset(prim->getRenderMaterialID(i));
                if (te->getGlow() > 0.f) f["glow"] = ll_round(te->getGlow(), 0.01f);
                if (te->getFullbright()) f["full_bright"] = true;
                if (const LLMaterialPtr m = te->getMaterialParams())
                {
                    static const char* ALPHA[] = { "none", "blend", "mask", "emissive" };
                    if (m->getNormalID().notNull()) f["normal_map"] = asset(m->getNormalID());
                    if (m->getSpecularID().notNull())
                    {
                        const LLColor4U s = m->getSpecularLightColor();
                        f["specular_map"] = asset(m->getSpecularID());
                        f["glossiness"] = static_cast<S32>(m->getSpecularLightExponent());
                        f["environment"] = static_cast<S32>(m->getEnvironmentIntensity());
                        f["specular_color"] = BDWords::colorText({ s.mV[VRED], s.mV[VGREEN], s.mV[VBLUE] });
                    }
                    if (m->getDiffuseAlphaMode() < 4) f["alpha_mode"] = ALPHA[m->getDiffuseAlphaMode()];
                    if (m->getDiffuseAlphaMode() == LLMaterial::DIFFUSE_ALPHA_MODE_MASK) f["alpha_cutoff"] = static_cast<S32>(m->getAlphaMaskCutoff());
                }
                else if (!te->getMaterialID().isNull()) f["maps_unknown"] = true;
                sides.append(f);
            }
            a["faces"] = sides;
        }
        list_of.append(a);
    }
    return summary(root).with("prims", list_of);
}

void header(const char* message, bool group = false, const LLUUID& group_id = LLUUID::null)
{
    gMessageSystem->newMessage(message);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    if (group) gMessageSystem->addUUIDFast(_PREHASH_GroupID, group_id);
}

void sendTo(LLViewerObject* object)
{
    LLViewerRegion* region = object->getRegion();
    if (!region) { gMessageSystem->clearMessage(); throw BDError("The object is gone."); }
    gMessageSystem->sendReliable(region->getHost());
}

// ------------------------------------------------------------ moving

struct Target { LLUUID id; bool whole = false; U8 type = 0; LLVector3 position, size; LLQuaternion rotation; };

LLViewerObject* movable(const LLUUID& id)
{
    LLViewerObject* object = BDCommands::mayWorkOn(id);
    if (!object->permMove() || object->isPermanentEnforced()) throw BDError("You may not move this object, or it is locked.");
    return object;
}

void sendPlace(const Target& t)
{
    LLViewerObject* object = movable(t.id);
    U8 data[64];
    S32 size = 0;
    auto pack = [&](const LLVector3& v, EMsgVariableType type) { htolememcpy(&data[size], v.mV, type, 12); size += 12; };
    if (t.type & UPD_POSITION) pack(t.position, MVT_LLVector3);
    if (t.type & UPD_ROTATION) pack(t.rotation.packToVector3(), MVT_LLQuaternion);
    if (t.type & UPD_SCALE) pack(t.size, MVT_LLVector3);
    header("MultipleObjectUpdate");
    gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
    gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, object->getLocalID());
    gMessageSystem->addU8Fast(_PREHASH_Type, t.type);
    gMessageSystem->addBinaryDataFast(_PREHASH_Data, data, size);
    sendTo(object);
}

bool isThere(const Target& t)
{
    LLViewerObject* object = BDObjects::get(t.id);
    if ((t.type & UPD_POSITION) && dist_vec(object->getPosition(), t.position) > 0.02f) return false;
    if ((t.type & UPD_ROTATION) && std::abs(dot(object->getRotation(), t.rotation)) < 0.9999f) return false;
    return !(t.type & UPD_SCALE) || dist_vec(object->getScale(), t.size) < 0.02f;
}

LLVector3 facing()
{
    LLVector3 at = gAgent.getAtAxis();
    at.mV[VZ] = 0.f;
    if (at.normalize() < 0.01f) at.set(1.f, 0.f, 0.f);
    return at;
}

/// In the region's directions; forward and left as the avatar faces, or for an attachment as its point does.
LLVector3 direction(const std::string& word, bool attached)
{
    const LLVector3 forward = attached ? LLVector3::x_axis : facing(), left = LLVector3::z_axis % forward;
    if (word == "forward") return forward;
    if (word == "back") return -forward;
    if (word == "left") return left;
    if (word == "right") return -left;
    if (word == "up" || word == "z") return LLVector3::z_axis;
    if (word == "down") return -LLVector3::z_axis;
    if (word == "north" || word == "y") return LLVector3::y_axis;
    if (word == "south") return -LLVector3::y_axis;
    if (word == "west") return -LLVector3::x_axis;
    if (word == "east" || word == "x") return LLVector3::x_axis;
    throw BDError("\"" + word + "\" isn't a direction.");
}

LLVector3 vector(const LLSD& args, const char* key)
{
    const auto v = BDWords::three(args[key].asString(), key);
    return { static_cast<F32>(v[0]), static_cast<F32>(v[1]), static_cast<F32>(v[2]) };
}

LLQuaternion rotation(const LLSD& args, const char* key)
{
    const LLVector3 v = vector(args, key) * DEG_TO_RAD;
    LLQuaternion q;
    q.setEulerAngles(v.mV[VX], v.mV[VY], v.mV[VZ]);
    return q;
}

/// How far it reaches from its middle along a direction, and where that middle is.
struct Reach { LLVector3 middle; F32 half; };
Reach reach(LLViewerObject* object, const LLVector3& way)
{
    const LLBBox box = object->getBoundingBoxAgent();
    const LLVector3 half = box.getExtentLocal() * 0.5f;
    F32 sum = 0.f;
    const LLVector3 axes[] = { LLVector3::x_axis, LLVector3::y_axis, LLVector3::z_axis };
    for (int i = 0; i < 3; ++i) sum += std::abs((axes[i] * box.getRotation()) * way) * half.mV[i];
    return { box.getCenterAgent(), sum };
}

LLSD moveObject(const LLSD& args)
{
    const bool places = args.has("by") || args.has("position") || args.has("next_to"), turns = args.has("turn") || args.has("rotation"), sizes = args.has("size") || args.has("scale");
    if (!places && !turns && !sizes) throw BDError("Say how to move it: by, position, turn, rotation, size, scale or next_to.");
    if ((args.has("side") || args.has("gap")) && !args.has("next_to")) throw BDError("`side` and `gap` go with next_to.");
    if ((args.has("next_to") && (args.has("by") || args.has("position") || turns || sizes)) || (args.has("size") && args.has("scale")) || (args.has("turn") && args.has("rotation"))) throw BDError("Those don't go together: use one after the other.");
    const LLUUID root = rootOf(args);
    Ids parts = partsOf(root, args["prims"].asString());
    LLUUID other;
    if (args.has("next_to")) other = BDObjects::get(BDObjects::find(args["next_to"].asString()))->getRootEdit()->getID();
    BDObjects::ask({ root }, 5.f);
    const bool linked = allParts(root).size() > 1, whole = parts.empty();
    if (whole) parts = { root };
    const F64 scale = args.has("scale") ? args["scale"].asReal() : 1.0;
    if (!(scale > 0.0) || scale > 1000.0) throw BDError("`scale` has to be more than 0.");
    if (args.has("size") && whole && linked) throw BDError("`size` is for one part. For a whole linked object, use scale.");

    std::vector<Target> targets;
    LLSD was = LLSD::emptyArray();
    for (const LLUUID& id : parts)
    {
        LLViewerObject* object = movable(id);
        LLViewerObject* top = object->getRootEdit();
        const bool is_root = object == top, attached = object->isAttachment();
        if (is_root && !whole && linked && (places || turns)) throw BDError("The root can't move without the rest. Leave `prims` out, or move the other parts.");
        Target t{ id, whole, 0, object->getPosition(), object->getScale(), object->getRotation() };
        const LLQuaternion in_parent = is_root ? LLQuaternion() : ~top->getRotation(); // from the region's directions to the root's
        if (args.has("position")) t.position = vector(args, "position");
        if (args.has("by"))
        {
            LLVector3 by;
            for (const BDWords::Step& step : BDWords::steps(args["by"].asString())) by += direction(step.direction, attached) * static_cast<F32>(step.meters);
            t.position += by * in_parent;
        }
        if (args.has("rotation")) t.rotation = rotation(args, "rotation");
        if (args.has("turn"))
        {
            const BDWords::Turn turn = BDWords::turn(args["turn"].asString());
            const F32 angle = static_cast<F32>(turn.degrees) * DEG_TO_RAD;
            if (turn.axis == 'u') t.rotation = t.rotation * LLQuaternion(angle, LLVector3::z_axis * in_parent);
            else t.rotation = LLQuaternion(angle, turn.axis == 'x' ? LLVector3::x_axis : turn.axis == 'y' ? LLVector3::y_axis : LLVector3::z_axis) * t.rotation;
        }
        if (args.has("next_to"))
        {
            if (!whole || attached || other == root) throw BDError("next_to puts one whole object beside another.");
            LLViewerObject* beside = BDObjects::get(other);
            if (beside->isAttachment() || beside->getRegion() != object->getRegion()) throw BDError("next_to takes an object that stands in the same region.");
            const LLVector3 way = direction(args.has("side") ? args["side"].asString() : "right", false);
            const Reach there = reach(beside, way), here = reach(object, way);
            const F32 gap = static_cast<F32>(args["gap"].asReal());
            if (!std::isfinite(gap) || std::abs(gap) > 256.f) throw BDError("`gap` is too far.");
            t.position += there.middle + way * (there.half + here.half + gap) - here.middle;
        }
        if (args.has("size")) t.size = vector(args, "size");
        if (args.has("scale")) t.size *= static_cast<F32>(scale);
        if (!t.position.isFinite() || !t.size.isFinite() || !t.rotation.isFinite()) throw BDError("Those numbers are out of range.");
        if (places) t.type |= UPD_POSITION;
        if (turns) t.type |= UPD_ROTATION;
        if (sizes) t.type |= UPD_SCALE;
        if (sizes && (llmin(t.size.mV[VX], t.size.mV[VY], t.size.mV[VZ]) < 0.0099f || llmax(t.size.mV[VX], t.size.mV[VY], t.size.mV[VZ]) > 64.01f)) throw BDError("A part can be from 0.01 to 64 meters along each side.");
        if (places && is_root && !attached)
        {
            const F32 width = object->getRegion()->getWidth();
            if (t.position.mV[VX] < 0 || t.position.mV[VY] < 0 || t.position.mV[VX] > width || t.position.mV[VY] > width || t.position.mV[VZ] < 0 || t.position.mV[VZ] > 4096.f) throw BDError("That place is outside this region.");
        }
        if (sizes && !object->permModify()) throw BDError("You may not modify this object.");
        if (whole && linked) t.type |= UPD_LINKED_SETS | (sizes ? UPD_UNIFORM : 0);
        targets.push_back(t);
        was.append(place(object).with("id", id));
    }
    for (Target& t : targets)
    {
        // Resizing a whole object goes on its own: the region works out the other parts from it.
        if ((t.type & UPD_UNIFORM) && (t.type & (UPD_POSITION | UPD_ROTATION)))
        {
            Target size = t;
            size.type = UPD_SCALE | UPD_LINKED_SETS | UPD_UNIFORM;
            sendPlace(size);
            Target rest = t;
            rest.type &= ~(UPD_SCALE | UPD_UNIFORM);
            sendPlace(rest);
        }
        else sendPlace(t);
    }
    const bool done = soon(8.0, [&] { return std::all_of(targets.begin(), targets.end(), isThere); });
    LLSD a = LLSD().with("object", summary(root)).with("was", was);
    if (!done)
    {
        if (!BDObjects::get(root)->flagUsePhysics()) throw BDError("The region was asked, but it isn't there or not that size after 8 seconds. It may be the land's edge or limits, or the parts would be too small or far apart. Look with object_parts.");
        a["unconfirmed"] = true; // it moves by itself
    }
    return a.with("said", std::string(sizes ? "resized " : places ? "moved " : "turned ") + quoted(objectName(root)));
}

// ------------------------------------------------------------ settings

void sendPermission(LLViewerObject* object, U8 field, bool set, U32 mask)
{
    header("ObjectPermissions");
    gMessageSystem->nextBlockFast(_PREHASH_HeaderData);
    gMessageSystem->addBOOLFast(_PREHASH_Override, false);
    gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
    gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, object->getLocalID());
    gMessageSystem->addU8Fast(_PREHASH_Field, field);
    gMessageSystem->addBOOLFast(_PREHASH_Set, set);
    gMessageSystem->addU32Fast(_PREHASH_Mask, mask);
    sendTo(object);
}

LLUUID myGroup(const std::string& wanted)
{
    if (wanted == "none") return LLUUID::null;
    std::vector<BDRules::Thing> groups;
    for (const LLGroupData& group : gAgent.mGroups) groups.push_back({ group.mID, group.mName });
    return BDRules::pick(groups, wanted, "group of yours");
}

LLSD editObject(const LLSD& args)
{
    if (args.size() < 2 || (args.size() == 2 && args.has("prims"))) throw BDError("Say what to change.");
    const LLUUID root = rootOf(args);
    const Ids parts = partsOf(root, args["prims"].asString());
    if (parts.size() > 1) throw BDError("One part at a time.");
    const LLUUID id = parts.empty() ? root : parts[0];
    static const std::vector<std::string> WHOLE{ "next_copy", "next_modify", "next_transfer", "share_with_group", "anyone_copy", "anyone_move", "locked", "group", "physical", "temporary", "phantom" };
    const bool whole = std::any_of(WHOLE.begin(), WHOLE.end(), [&](const std::string& key) { return args.has(key); });
    if (args["temporary"].asBoolean()) throw BDError("The region deletes temporary objects for good, so programs can't make one temporary. The person can, in the build window.");
    if (whole && id != root) throw BDError("A linked part only has a name and a description of its own.");
    if (args.has("name")) BDCommands::checkName(args["name"].asString());
    const std::string description = args["description"].asString();
    if (description.size() > 127 || description.find_first_of("|\r\n") != std::string::npos) throw BDError("Second Life doesn't take that description: at most 127 bytes, no | and no line breaks.");
    const LLUUID group = args.has("group") ? myGroup(args["group"].asString()) : LLUUID::null;
    BDObjects::ask({ id, root }, 8.f, true);

    LLViewerObject* object = BDCommands::mayWorkOn(id);
    const BDObjects::Properties* p = BDObjects::properties(id);
    if (!p) throw BDError("The region didn't say what the object is like now. Try again.");
    const LLPermissions perm = p->permissions;
    const bool yours = perm.getOwner() == gAgent.getID() && !perm.isGroupOwned();
    if (!object->permModify() && !(yours && args.has("locked"))) throw BDError("You may not modify this object, or it is locked.");
    if (!yours && std::any_of(WHOLE.begin(), WHOLE.end(), [&](const std::string& key) { return args.has(key); })) throw BDError("Only for what you own.");
    if (object->isAttachment() && (args.has("physical") || args.has("temporary") || args.has("phantom"))) throw BDError("Not for what is worn.");
    if (args["anyone_copy"].asBoolean() && (perm.getMaskOwner() & (PERM_COPY | PERM_TRANSFER)) != (PERM_COPY | PERM_TRANSFER)) throw BDError("Anyone can only copy what you may copy and give away yourself.");
    if (args.has("next_copy") || args.has("next_modify") || args.has("next_transfer"))
    {
        auto wanted = [&](const char* key, U32 bit) { return args.has(key) ? args[key].asBoolean() : (perm.getMaskNextOwner() & bit) != 0; };
        const BDRules::Next give{ wanted("next_copy", PERM_COPY), wanted("next_modify", PERM_MODIFY), wanted("next_transfer", PERM_TRANSFER) };
        const U32 base = perm.getMaskBase();
        if (auto no = BDRules::mayNotGive(give, { (base & PERM_COPY) != 0, (base & PERM_MODIFY) != 0, (base & PERM_TRANSFER) != 0 })) throw BDError(*no);
        // Transfer first: one of copy and transfer has to be there all the time.
        sendPermission(object, PERM_NEXT_OWNER, true, PERM_TRANSFER);
        sendPermission(object, PERM_NEXT_OWNER, give.copy, PERM_COPY);
        sendPermission(object, PERM_NEXT_OWNER, give.modify, PERM_MODIFY);
        if (!give.transfer) sendPermission(object, PERM_NEXT_OWNER, false, PERM_TRANSFER);
    }
    if (args.has("anyone_copy")) sendPermission(object, PERM_EVERYONE, args["anyone_copy"].asBoolean(), PERM_COPY);
    if (args.has("anyone_move")) sendPermission(object, PERM_EVERYONE, args["anyone_move"].asBoolean(), PERM_MOVE);
    if (args.has("group"))
    {
        header("ObjectGroup", true, group);
        gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
        gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, object->getLocalID());
        sendTo(object);
    }
    if (args.has("share_with_group")) sendPermission(object, PERM_GROUP, args["share_with_group"].asBoolean(), PERM_MODIFY | PERM_MOVE | PERM_COPY);
    auto sendText = [&](const char* message, const char* field, const std::string& text)
    {
        header(message);
        gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
        gMessageSystem->addU32Fast(_PREHASH_LocalID, object->getLocalID());
        gMessageSystem->addString(field, text);
        sendTo(object);
    };
    if (args["locked"].isDefined() && !args["locked"].asBoolean()) sendPermission(object, PERM_OWNER, true, PERM_MOVE | PERM_MODIFY); // before the rest, which needs it
    if (args.has("name")) sendText("ObjectName", "Name", args["name"].asString());
    if (args.has("description")) sendText("ObjectDescription", "Description", description);
    const bool physical = args.has("physical") ? args["physical"].asBoolean() : object->flagUsePhysics(), temporary = args.has("temporary") ? args["temporary"].asBoolean() : object->flagTemporaryOnRez(),
               phantom = args.has("phantom") ? args["phantom"].asBoolean() : object->flagPhantom();
    if (args.has("physical") || args.has("temporary") || args.has("phantom"))
    {
        header("ObjectFlagUpdate");
        gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, object->getLocalID());
        gMessageSystem->addBOOLFast(_PREHASH_UsePhysics, physical);
        gMessageSystem->addBOOL("IsTemporary", temporary);
        gMessageSystem->addBOOL("IsPhantom", phantom);
        gMessageSystem->addBOOL("CastsShadows", false);
        sendTo(object);
    }
    if (args["locked"].asBoolean()) sendPermission(object, PERM_OWNER, false, PERM_MOVE | PERM_MODIFY);

    std::string missing;
    const F64 start = now();
    do
    {
        llcoro::suspendUntilTimeout(0.7f);
        BDObjects::ask({ id }, 4.f, true);
        const BDObjects::Properties* is = BDObjects::properties(id);
        LLViewerObject* o = BDObjects::get(id);
        missing.clear();
        auto check = [&](const char* key, bool ok) { if (args.has(key) && !ok) missing += (missing.empty() ? "" : ", ") + std::string(key); };
        if (!is) { missing = "everything"; continue; }
        const LLPermissions& q = is->permissions;
        auto same = [&](const char* key, U32 mask, U32 bit) { check(key, ((mask & bit) != 0) == args[key].asBoolean()); };
        check("name", is->name == args["name"].asString());
        check("description", is->description == description);
        same("next_copy", q.getMaskNextOwner(), PERM_COPY);
        same("next_modify", q.getMaskNextOwner(), PERM_MODIFY);
        same("next_transfer", q.getMaskNextOwner(), PERM_TRANSFER);
        same("anyone_copy", q.getMaskEveryone(), PERM_COPY);
        same("anyone_move", q.getMaskEveryone(), PERM_MOVE);
        same("share_with_group", q.getMaskGroup(), PERM_MODIFY);
        check("locked", ((q.getMaskOwner() & PERM_MOVE) == 0) == args["locked"].asBoolean());
        check("group", q.getGroup() == group);
        check("physical", o->flagUsePhysics() == physical);
        check("temporary", o->flagTemporaryOnRez() == temporary);
        check("phantom", o->flagPhantom() == phantom);
    } while (!missing.empty() && now() - start < 8.0);
    if (!missing.empty()) throw BDError("The region was asked, but this isn't so after 8 seconds: " + missing + ". Look with object_info.");
    return LLSD().with("object", summary(root)).with("said", "changed the settings of " + quoted(objectName(id)));
}

// ------------------------------------------------------------ faces

struct Look { LLUUID item, asset; bool given = false; };

Look look(const LLSD& args, const char* key, LLAssetType::EType type, const char* none)
{
    const std::string wanted = args[key].asString();
    if (wanted.empty()) return {};
    if (wanted == none) return { LLUUID::null, type == LLAssetType::AT_TEXTURE && wanted == "blank" ? IMG_WHITE : LLUUID::null, true };
    if (LLUUID::validate(wanted) && !gInventory.getItem(LLUUID(wanted)))
    {
        if (LLUUID(wanted).isNull()) throw BDError(std::string("`") + key + "` can't be the null UUID.");
        return { LLUUID::null, LLUUID(wanted), true };
    }
    LLUUID id = BDCommands::findInventory(wanted, false);
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (item->getIsLinkType()) { id = item->getLinkedUUID(); item = gInventory.getItem(id); }
    if (!item || item->getType() != type) throw BDError("\"" + wanted + "\" isn't a " + (type == LLAssetType::AT_MATERIAL ? "PBR material." : "texture."));
    if (!item->isFinished() || item->getAssetUUID().isNull()) throw BDError("Second Life hasn't sent all about " + quoted(item->getName()) + " yet. Try again.");
    return { id, item->getAssetUUID(), true };
}

U8 byte(const LLSD& args, const char* key)
{
    const S32 n = args[key].asInteger();
    if (n < 0 || n > 255) throw BDError(std::string("`") + key + "` goes from 0 to 255.");
    return static_cast<U8>(n);
}

LLSD setObjectFaces(const LLSD& args)
{
    static const std::vector<std::string> WHAT{ "texture", "material", "normal_map", "specular_map", "glossiness", "environment", "specular_color", "alpha_mode", "alpha_cutoff", "color", "transparency", "glow", "full_bright" };
    if (std::none_of(WHAT.begin(), WHAT.end(), [&](const std::string& key) { return args.has(key); })) throw BDError("Say what to change: texture, material, normal_map, specular_map, glossiness, environment, specular_color, alpha_mode, alpha_cutoff, color, transparency, glow or full_bright.");
    const LLUUID root = rootOf(args);
    Ids parts = partsOf(root, args["prims"].asString());
    if (parts.empty()) parts = allParts(root);
    const std::vector<S32> some = BDWords::numbers(args["faces"].asString(), 0, 44, "face");
    const Look texture = look(args, "texture", LLAssetType::AT_TEXTURE, "blank"), material = look(args, "material", LLAssetType::AT_MATERIAL, "none"),
               normal = look(args, "normal_map", LLAssetType::AT_TEXTURE, "none"), specular = look(args, "specular_map", LLAssetType::AT_TEXTURE, "none");
    const bool tints = args.has("color"), fades = args.has("transparency"), glows = args.has("glow"), shines = args.has("full_bright"), tints_shine = args.has("specular_color");
    const auto color = tints ? BDWords::color(args["color"].asString()) : std::array<U8, 3>{}, shine = tints_shine ? BDWords::color(args["specular_color"].asString()) : std::array<U8, 3>{};
    const F64 transparency = args["transparency"].asReal(), glow = args["glow"].asReal();
    if (!(transparency >= 0 && transparency <= 100)) throw BDError("`transparency` goes from 0 to 100.");
    if (!(glow >= 0 && glow <= 1)) throw BDError("`glow` goes from 0 to 1.");
    const U8 glossiness = byte(args, "glossiness"), environment = byte(args, "environment"), cutoff = byte(args, "alpha_cutoff");
    static const std::map<std::string, U8> ALPHA{ { "none", LLMaterial::DIFFUSE_ALPHA_MODE_NONE }, { "blend", LLMaterial::DIFFUSE_ALPHA_MODE_BLEND }, { "mask", LLMaterial::DIFFUSE_ALPHA_MODE_MASK }, { "emissive", LLMaterial::DIFFUSE_ALPHA_MODE_EMISSIVE } };
    if (args.has("alpha_mode") && !ALPHA.count(args["alpha_mode"].asString())) throw BDError("`alpha_mode` is none, blend, mask or emissive.");
    const bool maps = normal.given || specular.given || tints_shine || args.has("glossiness") || args.has("environment") || args.has("alpha_mode") || args.has("alpha_cutoff");

    BDObjects::ask({ root }, 5.f);
    if (texture.item.notNull() || material.item.notNull() || normal.item.notNull() || specular.item.notNull())
    {
        for (const LLUUID& id : parts) BDObjects::refreshContents(id); // to see whether it is in there already
    }
    // Everything is checked before anything changes.
    auto check = [&](const LLUUID& id)
    {
        LLViewerObject* prim = BDCommands::mayWorkOn(id);
        if (!prim->permModify() || prim->isPermanentEnforced()) throw BDError("You may not modify this object.");
        if (material.given && prim->isSelected() && gSavedSettings.getBOOL("FSShowSelectedInBlinnPhong")) throw BDError("The object is selected in Backdraft. It has to be let go first, or its material can't change.");
        return prim;
    };
    S32 changed = 0;
    std::vector<std::pair<LLUUID, U8>> faces;
    for (const LLUUID& id : parts)
    {
        LLViewerObject* prim = check(id);
        for (U8 i = 0; i < prim->getNumTEs(); ++i)
        {
            if (!some.empty() && std::find(some.begin(), some.end(), i) == some.end()) continue;
            const LLTextureEntry* te = prim->getTE(i);
            if (!te) continue;
            if (maps && !te->getMaterialID().isNull() && !te->getMaterialParams()) throw BDError("Backdraft doesn't know the maps on face " + std::to_string(i) + " yet. Try again in a moment.");
            faces.emplace_back(id, i);
        }
        if (parts.size() == 1 && !some.empty() && some.back() >= prim->getNumTEs()) throw BDError("There is no face " + std::to_string(some.back()) + ": it has " + std::to_string(prim->getNumTEs()) + ".");
    }
    if (faces.empty()) throw BDError("None of the parts has such a face.");
    for (const Look* one : { &texture, &material, &normal, &specular })
    {
        if (one->item.isNull()) continue;
        const LLViewerInventoryItem* item = gInventory.getItem(one->item);
        if (!item) throw BDError("The inventory item is gone.");
        if (BDRules::moves(item->getName(), item->getPermissions().allowCopyBy(gAgent.getID()), true, args["allow_move"].asBoolean()) && parts.size() > 1) throw BDError(quoted(item->getName()) + " can't be copied, so it can only go on one part.");
    }
    for (const LLUUID& id : parts)
    {
        LLViewerObject* prim = check(id);
        for (const Look* one : { &texture, &material, &normal, &specular })
        {
            if (one->item.isNull()) continue;
            LLPointer<LLViewerInventoryItem> item = gInventory.getItem(one->item);
            // Without full permissions, Second Life wants it inside the object too.
            const auto source = item && gInventory.isObjectDescendentOf(one->item, gInventory.getLibraryRootFolderID()) ? LLToolDragAndDrop::SOURCE_LIBRARY : LLToolDragAndDrop::SOURCE_AGENT;
            if (!item || !LLToolDragAndDrop::handleDropMaterialProtections(prim, item, source, LLUUID::null)) throw BDError("The object doesn't take what isn't full permission. " + std::to_string(changed) + " faces are changed.");
        }
        bool te_changed = false;
        for (const auto& [on, i] : faces)
        {
            if (on != id) continue;
            LLTextureEntry* te = prim->getTE(i);
            if (material.given) prim->setRenderMaterialID(i, material.asset, true);
            if (texture.given) prim->setTETexture(i, texture.asset);
            if (tints || fades)
            {
                LLColor4 c = te->getColor();
                if (tints) c.set(color[0] / 255.f, color[1] / 255.f, color[2] / 255.f, c.mV[VALPHA]);
                if (fades) c.mV[VALPHA] = static_cast<F32>(1.0 - transparency / 100.0);
                prim->setTEColor(i, c);
                if (prim->getRenderMaterialID(i).notNull())
                {
                    LLGLTFMaterial tint;
                    if (const LLGLTFMaterial* has = te->getGLTFMaterialOverride()) tint = *has;
                    LLColor4 factor = tint.mBaseColor;
                    if (tints) { const LLColor4 linear = linearColor4(c); factor.set(linear.mV[VRED], linear.mV[VGREEN], linear.mV[VBLUE], factor.mV[VALPHA]); }
                    if (fades) factor.mV[VALPHA] = c.mV[VALPHA];
                    tint.setBaseColorFactor(factor, true);
                    LLGLTFMaterialList::queueModify(prim, i, &tint);
                }
            }
            if (glows) prim->setTEGlow(i, static_cast<F32>(glow));
            if (shines) prim->setTEFullbright(i, args["full_bright"].asBoolean() ? 1 : 0);
            te_changed = te_changed || texture.given || tints || fades || glows || shines;
            if (maps)
            {
                const LLMaterialPtr has = te->getMaterialParams();
                LLMaterialPtr m = has ? new LLMaterial(*has) : new LLMaterial();
                if (normal.given) m->setNormalID(normal.asset);
                if (specular.given) m->setSpecularID(specular.asset);
                if (args.has("glossiness")) m->setSpecularLightExponent(glossiness);
                if (args.has("environment")) m->setEnvironmentIntensity(environment);
                if (tints_shine) m->setSpecularLightColor(LLColor4U(shine[0], shine[1], shine[2], 255));
                if (args.has("alpha_mode")) m->setDiffuseAlphaMode(ALPHA.at(args["alpha_mode"].asString()));
                if (args.has("alpha_cutoff")) m->setAlphaMaskCutoff(cutoff);
                LLMaterialMgr::getInstance()->put(id, i, *m);
                prim->setTEMaterialParams(i, m);
            }
            ++changed;
        }
        if (te_changed) prim->sendTEUpdate();
    }
    if (material.given || tints || fades) LLGLTFMaterialList::flushUpdates();

    // The viewer shows it at once. If the region refuses, it sends back what it had.
    llcoro::suspendUntilTimeout(2.f);
    const auto close_to = [](F32 a, F64 b) { return fabs(a - b) < 0.006; }; // they are sent as bytes
    bool other_ways = maps;         // those are sent by another way, whose answer can't be seen here
    for (const auto& [id, i] : faces)
    {
        LLViewerObject* prim = BDObjects::get(id);
        const LLTextureEntry* te = prim->getTE(i);
        other_ways = other_ways || ((tints || fades) && prim->getRenderMaterialID(i).notNull());
        const bool color_kept = te && (!tints || (close_to(te->getColor().mV[VRED], color[0] / 255.0) && close_to(te->getColor().mV[VGREEN], color[1] / 255.0) && close_to(te->getColor().mV[VBLUE], color[2] / 255.0)))
            && (!fades || close_to(te->getAlpha(), 1.0 - transparency / 100.0)) && (!glows || close_to(te->getGlow(), glow)) && (!shines || (te->getFullbright() != 0) == args["full_bright"].asBoolean());
        if (!te || !color_kept || (texture.given && te->getID() != texture.asset) || (material.given && prim->getRenderMaterialID(i) != material.asset)) throw BDError("The region took it back. It may not allow this texture or material here. Look with object_parts.");
    }
    LLSD a = LLSD().with("object", summary(root)).with("faces_changed", changed);
    if (other_ways) a["unconfirmed"] = true;
    return a.with("said", "changed " + std::to_string(changed) + (changed == 1 ? " face of " : " faces of ") + quoted(objectName(root)));
}

// ------------------------------------------------------------ rezzing, taking and linking

void mayRez()
{
    if (!isAgentAvatarValid() || !gAgent.getRegion()) throw BDError("The avatar isn't there yet.");
    if (RlvActions::isRlvEnabled() && (gRlvHandler.hasBehaviour(RLV_BHVR_REZ) || gRlvHandler.hasBehaviour(RLV_BHVR_INTERACT))) throw BDError("RLV doesn't allow rezzing now.");
}

/// Where it is to appear: `position`, or 2 m in front of the avatar.
LLVector3 rezPlace(const LLSD& args)
{
    const LLVector3 at = args.has("position") ? vector(args, "position") : gAgent.getPositionAgent() + facing() * 2.f;
    const F32 width = gAgent.getRegion()->getWidth();
    if (at.mV[VX] < 0 || at.mV[VY] < 0 || at.mV[VX] > width || at.mV[VY] > width || at.mV[VZ] < 0 || at.mV[VZ] > 4096.f) throw BDError("That place is outside this region.");
    return at;
}

/// What stands around now, and the newest event: to know what is new after asking for something.
struct Before
{
    std::set<LLUUID> things;
    S32 event = BDPrograms::instance().lastEvent();
    Before() { for (const BDRules::Thing& thing : BDObjects::around()) things.insert(thing.id); }
};

/// The avatar's own object that is new there, once the region shows it. Throws a BDError with what Second Life says about it.
LLUUID appeared(const Before& before, const LLVector3& at, const std::string& name, bool any_name, const std::string& if_not)
{
    LLUUID fresh;
    std::string refusal;
    soon(15.0, [&]
    {
        Ids maybe;
        for (const BDRules::Thing& thing : BDObjects::around())
        {
            LLViewerObject* object = gObjectList.findObject(thing.id);
            if (!before.things.count(thing.id) && object && !object->isAttachment() && object->permYouOwner() && dist_vec(object->getPositionAgent(), at) < 20.f) maybe.push_back(thing.id);
        }
        if (!maybe.empty())
        {
            BDObjects::ask(maybe, 3.f);
            for (const LLUUID& one : maybe)
            {
                const BDObjects::Properties* p = BDObjects::properties(one);
                if (p && (p->name == name || any_name)) { fresh = one; return true; }
            }
        }
        for (const std::string& alert : BDPrograms::instance().alertsAfter(before.event))
        {
            if (BDRules::refusesRez(alert)) { refusal = alert; return true; }
        }
        return false;
    });
    if (fresh.notNull()) return fresh;
    if (!refusal.empty()) throw BDError("Second Life refused: " + refusal + if_not);
    std::string said;
    for (const std::string& alert : BDPrograms::instance().alertsAfter(before.event)) said += " " + alert;
    throw BDError("Second Life was asked, but " + quoted(name) + " isn't there after 15 seconds." + (said.empty() ? " The land may not allow it, or be full." : " It said meanwhile:" + said) + if_not);
}

LLSD rezObject(const LLSD& args)
{
    LLUUID id = BDCommands::findInventory(args["item"].asString(), false);
    LLPointer<LLViewerInventoryItem> item = gInventory.getItem(id);
    if (item->getIsLinkType()) { id = item->getLinkedUUID(); item = gInventory.getItem(id); }
    if (!item || item->getType() != LLAssetType::AT_OBJECT) throw BDError("Only an object can be rezzed.");
    const std::string name = item->getName();
    BDCommands::mustBeOn();
    if (!item->isFinished()) throw BDError("Second Life hasn't sent all about " + quoted(name) + " yet. Try again.");
    if (!gInventory.isObjectDescendentOf(id, gInventory.getRootFolderID())) throw BDError(quoted(name) + " is in the Library. Copy it first.");
    if (gInventory.isObjectDescendentOf(id, gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH))) throw BDError(quoted(name) + " is in the Trash.");
    mayRez();
    if (gAgentAvatarp->isWearingAttachment(id)) throw BDError(quoted(name) + " is worn. It has to come off first.");
    const bool moves = BDRules::moves(name, item->getPermissions().allowCopyBy(gAgent.getID()), true, args["allow_move"].asBoolean());
    LLViewerRegion* region = gAgent.getRegion();
    const LLVector3 at = rezPlace(args);
    LLQuaternion turned;
    if (args.has("rotation")) turned = rotation(args, "rotation");

    const Before before;
    header("RezObject", true, FSCommon::getGroupForRezzing());
    gMessageSystem->nextBlock("RezData");
    gMessageSystem->addUUIDFast(_PREHASH_FromTaskID, LLUUID::null);
    gMessageSystem->addU8Fast(_PREHASH_BypassRaycast, 1);
    gMessageSystem->addVector3Fast(_PREHASH_RayStart, at + LLVector3(0.f, 0.f, 3.f));
    gMessageSystem->addVector3Fast(_PREHASH_RayEnd, at);
    gMessageSystem->addUUIDFast(_PREHASH_RayTargetID, LLUUID::null);
    // The place is where the ray ends. Otherwise the region looks for something it hits, and in the air there is nothing.
    gMessageSystem->addBOOLFast(_PREHASH_RayEndIsIntersection, true);
    gMessageSystem->addBOOLFast(_PREHASH_RezSelected, false);
    gMessageSystem->addBOOLFast(_PREHASH_RemoveItem, moves);
    pack_permissions_slam(gMessageSystem, item->getFlags(), item->getPermissions());
    gMessageSystem->nextBlockFast(_PREHASH_InventoryData);
    item->packMessage(gMessageSystem);
    gMessageSystem->sendReliable(region->getHost());
    if (moves)
    {
        // As the viewer does: the region puts it back if it can't be rezzed.
        gInventory.deleteObject(id);
        gInventory.notifyObservers();
    }

    const LLUUID fresh = appeared(before, at, name, (item->getFlags() & LLInventoryItemFlags::II_FLAGS_OBJECT_HAS_MULTIPLE_ITEMS) != 0,
        moves ? " Look in the inventory: it goes back there, or to Lost And Found." : "");
    LLSD a = LLSD::emptyMap();
    if (args.has("position") || args.has("rotation"))
    {
        LLViewerObject* object = BDObjects::get(fresh);
        Target t{ fresh, true, static_cast<U8>((args.has("position") ? UPD_POSITION : 0) | (args.has("rotation") ? UPD_ROTATION : 0) | (allParts(fresh).size() > 1 ? UPD_LINKED_SETS : 0)), at, object->getScale(), turned };
        sendPlace(t);
        if (!soon(6.0, [&] { return isThere(t); })) a["unconfirmed"] = "It is rezzed, but not exactly there.";
    }
    return a.with("object", summary(fresh)).with("moved", moves).with("said", "rezzed " + quoted(name));
}

LLSD makeBox(const LLSD& args)
{
    mayRez();
    const LLVector3 at = rezPlace(args), size = args.has("size") ? vector(args, "size") : LLVector3(0.5f, 0.5f, 0.5f);
    if (llmin(size.mV[VX], size.mV[VY], size.mV[VZ]) < 0.0099f || llmax(size.mV[VX], size.mV[VY], size.mV[VZ]) > 64.01f) throw BDError("A box can be from 0.01 to 64 meters along each side.");

    const Before before;
    header("ObjectAdd", true, FSCommon::getGroupForRezzing());
    gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
    gMessageSystem->addU8Fast(_PREHASH_Material, LL_MCODE_WOOD);
    gMessageSystem->addU32Fast(_PREHASH_AddFlags, 0);
    LLVolumeParams box;
    box.setType(LL_PCODE_PROFILE_SQUARE, LL_PCODE_PATH_LINE);
    box.setBeginAndEndS(0.f, 1.f);
    box.setBeginAndEndT(0.f, 1.f);
    box.setRatio(1, 1);
    box.setShear(0, 0);
    LLVolumeMessage::packVolumeParams(&box, gMessageSystem);
    gMessageSystem->addU8Fast(_PREHASH_PCode, LL_PCODE_VOLUME);
    gMessageSystem->addVector3Fast(_PREHASH_Scale, size);
    gMessageSystem->addQuatFast(_PREHASH_Rotation, LLQuaternion());
    gMessageSystem->addVector3Fast(_PREHASH_RayStart, at + LLVector3(0.f, 0.f, 3.f));
    gMessageSystem->addVector3Fast(_PREHASH_RayEnd, at);
    gMessageSystem->addU8Fast(_PREHASH_BypassRaycast, 1);
    gMessageSystem->addU8Fast(_PREHASH_RayEndIsIntersection, 1); // as in rezObject
    gMessageSystem->addU8Fast(_PREHASH_State, 0);
    gMessageSystem->addUUIDFast(_PREHASH_RayTargetID, LLUUID::null);
    gMessageSystem->sendReliable(gAgent.getRegion()->getHost());

    const LLUUID fresh = appeared(before, at, "Object", false, "");
    LLSD a = LLSD::emptyMap();
    Target t;
    t.id = fresh;
    t.whole = true;
    t.type = UPD_POSITION | UPD_SCALE;
    t.position = at;
    t.size = size;
    if (!isThere(t))
    {
        sendPlace(t);
        if (!soon(6.0, [&] { return isThere(t); })) a["unconfirmed"] = "It is made, but not exactly there or not that size.";
    }
    return a.with("object", summary(fresh)).with("said", "made a box");
}

LLSD derez(const LLSD& args, EDeRezDestination to, LLUUID folder)
{
    const LLUUID root = rootOf(args);
    BDObjects::ask({ root }, 8.f, true);
    const bool copy = to == DRD_ACQUIRE_TO_AGENT_INVENTORY, back = to == DRD_RETURN_TO_OWNER;
    std::set<LLUUID> before;
    auto itemsIn = [&]
    {
        LLInventoryModel::cat_array_t* cats = nullptr;
        LLInventoryModel::item_array_t* items = nullptr;
        gInventory.getDirectDescendentsOf(folder, cats, items);
        return items ? *items : LLInventoryModel::item_array_t();
    };
    if (!back)
    {
        if (folder.isNull()) throw BDError("The folder wasn't found.");
        BDCommands::loadInventory(folder);
        if (to != DRD_TRASH) BDCommands::mayPutIn(folder);
        for (const auto& item : itemsIn()) before.insert(item->getUUID());
    }
    LLViewerObject* object = BDCommands::mayWorkOn(root);
    const BDObjects::Properties* p = BDObjects::properties(root);
    if (!p) throw BDError("The region didn't say whose it is. Try again.");
    const std::string name = p->name;
    if (object->isAttachment()) throw BDError(quoted(name) + " is worn. Use take_off.");
    if (RlvActions::isRlvEnabled() && !rlvCanDeleteOrReturn(object)) throw BDError("RLV doesn't allow that now.");
    if (isAgentAvatarValid() && gAgentAvatarp->isSitting() && gAgentAvatarp->getRoot() == object) throw BDError("The avatar sits on it.");
    const bool yours = p->permissions.getOwner() == gAgent.getID() && !p->permissions.isGroupOwned();
    if (to == DRD_TRASH && !yours) throw BDError(quoted(name) + " isn't yours. Programs only delete the avatar's own objects.");
    if (copy && !(object->permCopy() && p->permissions.allowTransferTo(gAgent.getID()))) throw BDError("You may not take a copy of " + quoted(name) + ".");
    if (!copy && !back && (object->isPermanentEnforced() || !(yours || (p->permissions.allowTransferTo(gAgent.getID()) && object->permModify())))) throw BDError("You may not take " + quoted(name) + ".");
    if (!copy && !back && yours && !object->permMove()) throw BDError(quoted(name) + " is locked. Unlock it first with edit_object.");

    header("DeRezObject");
    gMessageSystem->nextBlockFast(_PREHASH_AgentBlock);
    gMessageSystem->addUUIDFast(_PREHASH_GroupID, gAgent.getGroupID());
    gMessageSystem->addU8Fast(_PREHASH_Destination, static_cast<U8>(to));
    gMessageSystem->addUUIDFast(_PREHASH_DestinationID, folder);
    gMessageSystem->addUUIDFast(_PREHASH_TransactionID, LLUUID::generateNewID());
    gMessageSystem->addU8Fast(_PREHASH_PacketCount, 1);
    gMessageSystem->addU8Fast(_PREHASH_PacketNumber, 0);
    gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
    gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, object->getLocalID());
    sendTo(object);

    LLUUID item_id;
    const bool gone = soon(15.0, [&]
    {
        if (!back && item_id.isNull())
        {
            for (const auto& item : itemsIn()) if (!before.count(item->getUUID()) && item->getType() == LLAssetType::AT_OBJECT && item->getName() == name) item_id = item->getUUID();
        }
        const LLViewerObject* is = gObjectList.findObject(root);
        return copy ? item_id.notNull() : !is || is->isDead();
    });
    if (!gone) throw BDError("Second Life was asked, but " + quoted(name) + (copy ? " isn't in the folder" : " is still there") + " after 15 seconds." + (back ? " The land may not allow it." : ""));
    if (!back && item_id.isNull()) soon(6.0, [&]
    {
        for (const auto& item : itemsIn()) if (!before.count(item->getUUID()) && item->getName() == name) item_id = item->getUUID();
        return item_id.notNull();
    });
    LLSD a = LLSD().with("said", (back ? "returned " : to == DRD_TRASH ? "moved to the Trash: " : copy ? "took a copy of " : "took ") + quoted(name));
    if (item_id.notNull()) a.with("item", item_id).with("path", BDCommands::inventoryPath(item_id));
    return a;
}

LLSD takeObject(const LLSD& args)
{
    const LLUUID folder = args.has("folder") ? BDCommands::findInventory(args["folder"].asString(), true) : gInventory.findCategoryUUIDForType(LLFolderType::FT_OBJECT);
    return derez(args, args["copy"].asBoolean() ? DRD_ACQUIRE_TO_AGENT_INVENTORY : DRD_TAKE_INTO_AGENT_INVENTORY, folder);
}

void sendList(const char* message, const Ids& ids)
{
    LLViewerObject* first = BDObjects::get(ids.front());
    header(message);
    for (const LLUUID& id : ids)
    {
        gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
        gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, BDObjects::get(id)->getLocalID());
    }
    sendTo(first);
}

LLSD linkObjects(const LLSD& args)
{
    Ids roots;
    for (const LLSD& one : llsd::inArray(args["objects"]))
    {
        const LLUUID id = BDObjects::get(BDObjects::find(one.asString()))->getRootEdit()->getID();
        if (std::find(roots.begin(), roots.end(), id) == roots.end()) roots.push_back(id);
    }
    if (roots.size() < 2) throw BDError("Name two objects or more.");
    BDObjects::ask(roots, 8.f, true);
    size_t parts = 0;
    LLUUID owner;
    for (const LLUUID& id : roots)
    {
        LLViewerObject* object = BDCommands::mayWorkOn(id);
        const BDObjects::Properties* p = BDObjects::properties(id);
        if (!p) throw BDError("The region didn't say whose they are. Try again.");
        if (object->isAttachment()) throw BDError(quoted(p->name) + " is worn, so it can't be linked.");
        if (!object->permModify() || object->isPermanentEnforced()) throw BDError("You may not modify " + quoted(p->name) + ".");
        if (owner.isNull()) owner = p->permissions.getOwner();
        if (p->permissions.getOwner() != owner || object->getRegion() != BDObjects::get(roots[0])->getRegion()) throw BDError("They need the same owner and region.");
        parts += allParts(id).size();
    }
    if (parts > 256) throw BDError("Together they have " + std::to_string(parts) + " parts, and 256 is the most.");
    sendList("ObjectLink", roots);
    if (!soon(10.0, [&] { return std::all_of(roots.begin(), roots.end(), [&](const LLUUID& id) { return BDObjects::get(id)->getRootEdit()->getID() == roots[0]; }); }))
    {
        throw BDError("The region was asked, but they aren't linked after 10 seconds. They may be too far apart. Look with object_parts.");
    }
    return LLSD().with("object", summary(roots[0])).with("said", "linked " + std::to_string(roots.size()) + " objects as " + quoted(objectName(roots[0])));
}

LLSD unlinkObject(const LLSD& args)
{
    const LLUUID root = rootOf(args);
    Ids parts = partsOf(root, args["prims"].asString());
    BDObjects::ask({ root }, 5.f);
    if (parts.empty()) parts = allParts(root);
    if (allParts(root).size() < 2) throw BDError("It is one part already.");
    LLViewerObject* object = BDCommands::mayWorkOn(root);
    if (object->isAttachment()) throw BDError("What is worn can't be unlinked.");
    if (!object->permModify() || object->isPermanentEnforced()) throw BDError("You may not modify this object.");
    for (size_t i = 0; i < parts.size(); i += 100) sendList("ObjectDelink", Ids(parts.begin() + i, parts.begin() + llmin(parts.size(), i + 100)));
    const bool all = std::find(parts.begin(), parts.end(), root) != parts.end();
    if (!soon(10.0, [&] { return std::all_of(parts.begin(), parts.end(), [&](const LLUUID& id) { LLViewerObject* is = BDObjects::get(id); return is->isRootEdit() && (!all || id != root || parts.size() > 1); }); }))
    {
        throw BDError("The region was asked, but not all are loose after 10 seconds. Look with object_parts.");
    }
    BDObjects::ask(parts, 6.f, true);
    LLSD loose = LLSD::emptyArray();
    for (const LLUUID& id : parts) loose.append(LLSD().with("id", id).with("name", objectName(id)));
    return LLSD().with("object", summary(root)).with("unlinked", loose).with("said", "unlinked " + std::to_string(parts.size()) + " parts of " + quoted(objectName(root)));
}

LLSD sitOnObject(const LLSD& args)
{
    const LLUUID id = BDObjects::find(args["object"].asString(), args["prim"].asString());
    BDObjects::ask({ id }, 3.f);
    BDCommands::mustBeOn();
    LLViewerObject* object = BDObjects::get(id);
    if (object->isAttachment()) throw BDError("That is worn.");
    if (!isAgentAvatarValid()) throw BDError("The avatar isn't there yet.");
    if (RlvActions::isRlvEnabled() && !RlvActions::canSit(object)) throw BDError("RLV doesn't allow sitting there.");
    const LLUUID root = object->getRootEdit()->getID();
    handle_object_sit(object, LLVector3::zero);
    if (!soon(8.0, [&] { return isAgentAvatarValid() && gAgentAvatarp->isSitting() && gAgentAvatarp->getRoot() && static_cast<LLViewerObject*>(gAgentAvatarp->getRoot())->getID() == root; }))
    {
        throw BDError("The region was asked, but the avatar doesn't sit there after 8 seconds. There may be no room.");
    }
    return LLSD().with("object_id", id).with("said", "sat down on " + quoted(objectName(id)));
}
}

std::vector<BDCommand> BDCommands::building()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission != BDPermission::Read;
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission CHANGE = BDPermission::Change;
    const BDParam PRIMS{ "prims", "string", PARTS };
    const char* THREE = " Three numbers, \"128, 64, 23.5\".";
    return {
        make("object_parts", BDPermission::Read, "How an object is built, part by part: link number, name, position, rotation (degrees), size and faces (texture, PBR material, maps, color, transparency, glow, full bright). A linked part's position and rotation are on its root, an attachment's on its point. Texture and material UUIDs only show for the avatar's own full-permission objects.",
             { OBJECT, PRIMS, { "faces", "boolean", "The faces too (default: when at most 10 parts are listed)." } }, objectParts),
        make("move_object", CHANGE, "Moves, turns or resizes an object, or some of its linked parts. `was` says how it was, to put it back.", {
            OBJECT, PRIMS, { "by", "string", "How far, in meters: \"up 0.5\", \"forward 1 left 25cm\", \"north 2\", \"x -0.1\". Forward and left are as the avatar faces." },
            { "position", "string", std::string("To this place in the region; a linked part, on its root; an attachment, on its point.") + THREE }, { "turn", "string", "\"left 90\", \"right 45\", \"around\", or \"x 15\" about its own axis." },
            { "rotation", "string", std::string("To these degrees about X, Y and Z.") + THREE }, { "size", "string", std::string("One part's size in meters.") + THREE }, { "scale", "number", "This many times as big: 2, 0.5." },
            { "next_to", "string", "Beside this other object: UUID or exact name." }, { "side", "string", "With next_to: right (the default), left, forward, back, up, down, north, south, east or west." }, { "gap", "number", "With next_to: meters between them (default 0)." } }, moveObject),
        make("edit_object", CHANGE, "Changes an object's settings. What is left out stays. Programs can't set things for sale, nor make them temporary: the region would delete them.", {
            OBJECT, { "prims", "string", "One linked part, for its own name or description: link number, exact name or UUID." }, { "name", "string", "At most 63 characters." }, { "description", "string", "At most 127 bytes." },
            { "next_copy", "boolean", "The next owner may copy it." }, { "next_modify", "boolean", "The next owner may modify it." }, { "next_transfer", "boolean", "The next owner may give it away." },
            { "share_with_group", "boolean", "Its group's members may move, copy and modify it." }, { "anyone_copy", "boolean", "Anyone may take a copy." }, { "anyone_move", "boolean", "Anyone may move it." }, { "locked", "boolean", "It can't be moved, changed or deleted." },
            { "group", "string", "One of the avatar's groups, by exact name or UUID, or \"none\"." }, { "physical", "boolean", "It falls and can be pushed." }, { "temporary", "boolean", "Only false: it stays." }, { "phantom", "boolean", "Avatars pass through it." } }, editObject),
        make("set_object_faces", CHANGE, "Changes how faces look: texture, PBR material, normal and specular maps, color, transparency, glow, full bright. What is left out stays, and so do repeats and offsets. Without full permissions, a texture or material is put into the object too.", {
            OBJECT, PRIMS, { "faces", "string", "Which faces, as scripts number them: \"0\", \"0,2-4\". Left out: all." }, { "texture", "string", "A texture's inventory path, item UUID or asset UUID, or \"blank\"." },
            { "material", "string", "A PBR material, given the same way, or \"none\" to take it off." }, { "normal_map", "string", "A texture, given the same way, or \"none\"." }, { "specular_map", "string", "A texture, given the same way, or \"none\"." },
            { "glossiness", "integer", "0 to 255." }, { "environment", "integer", "0 to 255." }, { "specular_color", "string", "As color." }, { "alpha_mode", "string", "none, blend, mask or emissive." }, { "alpha_cutoff", "integer", "For mask: 0 to 255." },
            { "color", "string", "\"#ff8800\", \"255, 136, 0\" or a plain name. It tints a PBR material." }, { "transparency", "number", "0 to 100 percent." }, { "glow", "number", "0 to 1." }, { "full_bright", "boolean", "As if fully lit." },
            { "allow_move", "boolean", "Put in what can't be copied: it leaves the inventory." } }, setObjectFaces),
        make("rez_object", CHANGE, "Rezzes an object from the inventory, 2 m in front of the avatar or at `position`. What can't be copied leaves the inventory: only with allow_move.", {
            { "item", "string", "Its inventory path or UUID.", true }, { "position", "string", std::string("Where in this region.") + THREE }, { "rotation", "string", std::string("Degrees about X, Y and Z.") + THREE }, { "allow_move", "boolean", "Rez what can't be copied." } }, rezObject),
        make("make_box", CHANGE, "Makes a new plain wooden box, 2 m in front of the avatar or at `position`. It is called \"Object\": edit_object names it.", {
            { "position", "string", std::string("Where in this region.") + THREE }, { "size", "string", std::string("In meters, from 0.01 to 64 (default 0.5 each way).") + THREE } }, makeBox),
        make("take_object", CHANGE, "Takes an object into the inventory, or a copy of it.", { OBJECT, { "copy", "boolean", "Take a copy and leave it standing." }, { "folder", "string", "Where to: path or UUID (default: Objects)." } }, takeObject),
        make("delete_object", CHANGE, "Moves one of the avatar's own objects from the land to the Trash.", { OBJECT }, [](const LLSD& args) { return derez(args, DRD_TRASH, gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH)); }),
        make("return_object", CHANGE, "Returns an object to its owner. The land decides whether the avatar may.", { OBJECT }, [](const LLSD& args) { return derez(args, DRD_RETURN_TO_OWNER, LLUUID::null); }),
        make("link_objects", CHANGE, "Links objects of one owner into one. The first becomes the root.", { { "objects", "strings", "Their UUIDs or exact names.", true } }, linkObjects),
        make("unlink_object", CHANGE, "Unlinks some parts, or takes the whole object apart.", { OBJECT, PRIMS }, unlinkObject),
        make("sit_on_object", BDPermission::Move, "Sits down on an object.", { OBJECT, { "prim", "string", "One of its linked prims: UUID, link number or exact name." } }, sitOnObject),
    };
}
