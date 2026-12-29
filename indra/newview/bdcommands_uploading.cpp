/**
 * @file bdcommands_uploading.cpp
 * @brief Programs: uploading files that are ready to go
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

#include "bdprepared.h"

#include "llagent.h"
#include "llagentbenefits.h"
#include "llappcorehttp.h"
#include "llappviewer.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "lleventcoro.h"
#include "llfile.h"
#include "llgltfmaterial.h"
#include "llinventorymodel.h"
#include "llmd5.h"
#include "llpermissions.h"
#include "llsdserialize.h"
#include "llviewerassetupload.h"
#include "llviewerinventory.h"
#include "llviewerregion.h"

namespace
{
constexpr F64 ANSWER_WITHIN = 40.0; // a program's own time limit is often a minute
constexpr S64 LARGEST = 64 * 1024 * 1024;

F64 now() { return LLTimer::getTotalSeconds(); }

struct Entry
{
    BDPrepared::File file;
    std::string digest;     // of the bytes in the folder: what was priced is what is sent
    std::optional<S32> price;
    std::string error;
    bool unsure = false;    // it may be there in spite of the error
    LLUUID item, asset;
    /// Sending it again would make a second one. A material's item is there before what is in it, and is used again.
    bool done() const { return asset.notNull() || (item.notNull() && file.kind != "material"); }
};

/// One prepared folder. It is kept until the viewer closes, so that calling again goes on and sends nothing twice.
struct Job
{
    std::vector<Entry> entries;
    bool busy = false;
};
std::map<std::string, std::shared_ptr<Job>> sJobs;

std::string bytesOf(const std::string& folder, const std::string& name)
{
    const std::string path = gDirUtilp->add(folder, name);
    llstat info;
    if (LLFile::stat(path, &info) != 0) throw BDError(name + " isn't in the folder.");
    if (info.st_size > LARGEST) throw BDError(name + " is too large.");
    llifstream in(path.c_str(), std::ios::in | std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad() || static_cast<S64>(bytes.size()) != static_cast<S64>(info.st_size)) throw BDError(name + " can't be read.");
    return bytes;
}

std::string digestOf(const std::string& bytes)
{
    LLMD5 md5;
    md5.update(bytes);
    md5.finalize();
    char hex[33];
    md5.hex_digest(hex);
    return hex;
}

/// The same bytes as when it was looked at first.
std::string bytesOf(const std::string& folder, const Entry& e)
{
    const std::string bytes = bytesOf(folder, e.file.data);
    if (digestOf(bytes) != e.digest) throw BDError(e.file.data + " has changed since. Have the files made ready again.");
    return bytes;
}

LLSD meshOf(const std::string& folder, const Entry& e)
{
    const std::string bytes = bytesOf(folder, e), &name = e.file.data;
    std::istringstream in(bytes);
    LLSD all;
    if (LLSDSerialize::fromXML(all, in) == LLSDParser::PARSE_FAILURE || !all.isMap() || !all["mesh_list"].isArray() || all["mesh_list"].size() == 0) throw BDError(name + " doesn't hold a mesh.");
    return all;
}

struct Http
{
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t adapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("BDUpload", LLAppViewer::instance()->getAppCoreHttp().getPolicy(LLAppCoreHttp::AP_UPLOADS));
    LLCore::HttpRequest::ptr_t request = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t options = std::make_shared<LLCore::HttpOptions>();
    Http() { options->setTimeout(120); options->setRetries(0); } // sent again, it could be there twice

    static LLSD checked(const LLSD& answer)
    {
        const LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(answer[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
        if (auto why = BDPrepared::refusal(answer)) throw BDError(*why);
        if (!status) throw BDError("Second Life didn't take it: " + status.toString());
        return answer;
    }
    LLSD post(const std::string& url, const LLSD& body) { return checked(adapter->postAndSuspend(request, url, body, options)); }
    LLSD post(const std::string& url, const std::string& bytes)
    {
        LLCore::BufferArray::ptr_t raw(new LLCore::BufferArray);
        raw->append(bytes.data(), bytes.size());
        return checked(adapter->postAndSuspend(request, url, raw, options));
    }
};

struct Settings { LLUUID into; std::string description; U32 next_owner = 0; };

struct Kind { LLAssetType::EType asset; LLInventoryType::EType inventory; LLFolderType::EType folder; };
Kind kindOf(const std::string& kind)
{
    if (kind == "texture") return { LLAssetType::AT_TEXTURE, LLInventoryType::IT_TEXTURE, LLFolderType::FT_TEXTURE };
    if (kind == "sound") return { LLAssetType::AT_SOUND, LLInventoryType::IT_SOUND, LLFolderType::FT_SOUND };
    if (kind == "animation") return { LLAssetType::AT_ANIMATION, LLInventoryType::IT_ANIMATION, LLFolderType::FT_ANIMATION };
    if (kind == "material") return { LLAssetType::AT_MATERIAL, LLInventoryType::IT_MATERIAL, LLFolderType::FT_MATERIAL };
    return { LLAssetType::AT_OBJECT, LLInventoryType::IT_OBJECT, LLFolderType::FT_OBJECT };
}

LLUUID folderFor(const Entry& e, const Settings& s)
{
    const LLUUID folder = s.into.notNull() ? s.into : gInventory.findUserDefinedCategoryUUIDForType(kindOf(e.file.kind).folder);
    if (folder.isNull()) throw BDError("There is no folder to put it in.");
    return folder;
}

std::string capability(const char* name)
{
    const std::string url = gAgent.getRegionCapability(name);
    if (url.empty()) throw BDError("This region doesn't take uploads.");
    return url;
}

LLSD request(const Entry& e, const Settings& s)
{
    const bool mesh = e.file.kind == "mesh";
    const LLUUID folder = folderFor(e, s);
    LLSD body = LLSD().with("folder_id", folder).with("asset_type", mesh ? "mesh" : LLAssetType::lookup(kindOf(e.file.kind).asset)).with("inventory_type", LLInventoryType::lookup(kindOf(e.file.kind).inventory))
        .with("name", e.file.name).with("description", s.description).with("next_owner_mask", static_cast<S32>(s.next_owner)).with("group_mask", 0).with("everyone_mask", 0);
    if (mesh) body["texture_folder_id"] = folder;
    else body["expected_upload_cost"] = 0;
    return body;
}

/// Asks for the place to send it to. Second Life says a mesh's price here, and nothing is made yet.
LLSD offer(Http& http, const std::string& folder, const Entry& e, const Settings& s)
{
    LLSD body = request(e, s);
    if (e.file.kind == "mesh") body["asset_resources"] = BDPrepared::toPrice(meshOf(folder, e));
    const std::string url = capability("NewFileAgentInventory");
    const LLSD answer = http.post(url, body);
    if (answer["uploader"].asString().empty()) throw BDError("Second Life gave no place to send it to.");
    return answer;
}

S32 priceOf(Http& http, const std::string& folder, const Entry& e, const Settings& s)
{
    const LLAgentBenefits& benefits = LLAgentBenefitsMgr::current();
    if (e.file.kind == "texture") return benefits.getTextureUploadCost(e.file.width, e.file.height);
    if (e.file.kind == "sound") return benefits.getSoundUploadCost();
    if (e.file.kind == "animation") return benefits.getAnimationUploadCost();
    if (e.file.kind == "material") return 0;
    const LLSD answer = offer(http, folder, e, s);
    if (!answer.has("upload_price")) throw BDError(*BDPrepared::mayNotSend(answer, true));
    return answer["upload_price"].asInteger();
}

void sendMaterial(const std::string& folder, Job& job, Entry& e, const Settings& s)
{
    std::map<std::string, LLUUID> textures;
    for (const BDPrepared::Use& use : e.file.uses)
    {
        const Entry& texture = job.entries[use.file];
        if (texture.asset.isNull()) throw BDError("Its texture " + texture.file.name + " isn't uploaded.");
        textures[use.stand_in] = texture.asset;
    }
    const std::string text = BDPrepared::withTextures(bytesOf(folder, e), textures);
    LLGLTFMaterial material;
    std::string warnings, errors;
    if (text.size() > LLGLTFMaterial::MAX_ASSET_LENGTH || !material.fromJSON(text, warnings, errors)) throw BDError("Its material can't be read.");
    std::ostringstream asset;
    LLSDSerialize::serialize(LLSD().with("version", LLGLTFMaterial::ASSET_VERSION).with("type", LLGLTFMaterial::ASSET_TYPE).with("data", material.asJSON()), asset, LLSDSerialize::LLSD_BINARY);
    capability("UpdateMaterialAgentInventory");
    BDCommands::mustBeOn();
    e.unsure = true;
    if (e.item.isNull()) e.item = BDCommands::newItem(folderFor(e, s), e.file.name, s.description, LLAssetType::AT_MATERIAL, LLInventoryType::IT_MATERIAL, s.next_owner);
    try { e.asset = BDCommands::saveItem("UpdateMaterialAgentInventory", e.item, LLAssetType::AT_MATERIAL, asset.str())["asset"].asUUID(); }
    catch (const BDError& no) { throw BDError(std::string(no.what()) + " An empty material is left in the folder."); }
}

/// Second Life says the price before anything is sent, and only what is free goes.
void send(Http& http, const std::string& folder, Job& job, Entry& e, const Settings& s)
{
    if (e.file.kind == "material") return sendMaterial(folder, job, e, s);
    const bool mesh = e.file.kind == "mesh";
    if (!mesh && priceOf(http, folder, e, s) != 0) throw BDError("It isn't free any more, so it wasn't uploaded.");
    const std::string bytes = mesh ? "" : bytesOf(folder, e);
    if (!mesh && !BDPrepared::looksLike(e.file.kind, bytes)) throw BDError("What was prepared isn't a " + e.file.kind + " as Second Life takes it.");
    const LLSD whole = mesh ? meshOf(folder, e) : LLSD();
    const LLSD offered = offer(http, folder, e, s);
    if (auto no = BDPrepared::mayNotSend(offered, mesh)) throw BDError(*no);
    BDCommands::mustBeOn();
    e.unsure = true;
    LLSD done;
    std::string failed;
    try { done = mesh ? http.post(offered["uploader"].asString(), whole) : http.post(offered["uploader"].asString(), bytes); }
    catch (const BDError& no) { failed = no.what(); }
    if (!failed.empty()) throw BDError(failed + " It may be there all the same: look in the folder.");
    if (done["state"].asString() != "complete" || done["new_inventory_item"].asUUID().isNull()) throw BDError("Second Life didn't say that it is done. Look in the folder.");
    e.item = done["new_inventory_item"].asUUID();
    e.asset = done["new_asset"].asUUID();
    if (done["upload_price"].asInteger() > 0) e.error = "Second Life says it took L$" + done["upload_price"].asString() + ", though it had said it was free.";
    const Kind kind = kindOf(e.file.kind);
    LLResourceUploadInfo info(LLTransactionID::tnull, kind.asset, e.file.name, s.description, 0, kind.folder, kind.inventory, s.next_owner, 0, 0, 0, folderFor(e, s), false);
    info.finishUpload(done); // shows it in the inventory
    if (LLViewerInventoryItem* item = gInventory.getItem(e.item)) item->fetchFromServer();
}

U32 nextOwner(const std::string& text)
{
    U32 mask = PERM_MOVE;
    std::string words = text.empty() ? "transfer" : text;
    LLStringUtil::toLower(words);
    std::replace(words.begin(), words.end(), ',', ' ');
    std::istringstream in(words);
    for (std::string word; in >> word;)
    {
        if (word == "all") mask |= PERM_COPY | PERM_MODIFY | PERM_TRANSFER;
        else if (word == "copy") mask |= PERM_COPY;
        else if (word == "modify") mask |= PERM_MODIFY;
        else if (word == "transfer") mask |= PERM_TRANSFER;
        else throw BDError("`next_owner` takes copy, modify and transfer, or all.");
    }
    if (!(mask & (PERM_COPY | PERM_TRANSFER))) throw BDError("The next owner has to be able to copy it or give it away.");
    return mask;
}

std::shared_ptr<Job> jobFor(const std::string& folder)
{
    // A path to another computer would send it the person's Windows name and password.
#if LL_WINDOWS
    const bool full = folder.size() > 3 && folder[1] == ':' && (folder[2] == '/' || folder[2] == '\\');
#else
    const bool full = folder.size() > 3 && folder[0] == '/' && folder[1] != '/';
#endif
    if (!full || !LLFile::isdir(folder)) throw BDError("`prepared` has to be the full path of a folder on this computer.");
    // What is in the files counts, not only their names: other files in the same folder are another job.
    const std::string list = bytesOf(folder, "upload.json");
    std::vector<BDPrepared::File> files = BDPrepared::read(list);
    std::vector<std::string> digests;
    std::string all = digestOf(list);
    size_t read = 0;
    for (BDPrepared::File& file : files)
    {
        digests.emplace_back();
        if (!file.refused.empty()) continue;
        const std::string bytes = bytesOf(folder, file.data);
        all += digests.back() = digestOf(bytes);
        if (file.kind == "texture")
        {
            const auto size = BDPrepared::sizeOf(bytes); // the price goes by it
            if (!size) file.refused = "what was prepared isn't a texture as Second Life takes it";
            else if (size->first != file.width || size->second != file.height) file.refused = "upload.json gives another size than the texture has";
        }
        if ((read += bytes.size()) > 16 * 1024 * 1024) // so that the viewer doesn't stand still
        {
            read = 0;
            llcoro::suspendUntilTimeout(0.01f);
        }
    }
    std::shared_ptr<Job>& job = sJobs[gAgent.getID().asString() + folder + digestOf(all)];
    if (!job)
    {
        job = std::make_shared<Job>();
        for (size_t i = 0; i < files.size(); ++i)
        {
            BDPrepared::File& file = files[i];
            Entry e;
            e.digest = digests[i];
            if (file.refused.empty())
            {
                LLInventoryObject::correctInventoryName(file.name);
                if (file.name.empty()) file.refused = "it has no name that Second Life takes";
            }
            e.file = std::move(file);
            job->entries.push_back(std::move(e));
        }
    }
    return job;
}

bool isOn()
{
    try { BDCommands::mustBeOn(); }
    catch (const BDError&) { return false; }
    return true;
}

LLSD upload(const LLSD& args)
{
    const F64 start = now();
    const std::string folder = args["prepared"].asString();
    const bool check = args["check_only"].asBoolean(), retry = args["retry"].asBoolean();
    Settings s;
    s.description = args["description"].asString();
    if (s.description.size() > 127 || s.description.find_first_of("|\r\n") != std::string::npos) throw BDError("Second Life doesn't take that description: at most 127 bytes, no | and no line breaks.");
    s.next_owner = nextOwner(args["next_owner"].asString());
    if (args.has("in"))
    {
        s.into = BDCommands::findInventory(args["in"].asString(), true);
        BDCommands::mayPutIn(s.into);
    }
    BDCommands::mustBeOn();
    const std::shared_ptr<Job> job = jobFor(folder);
    if (job->busy) throw BDError("That folder is being uploaded already.");
    struct Busy { Job& job; explicit Busy(Job& j) : job(j) { job.busy = true; } ~Busy() { job.busy = false; } } busy(*job);

    Http http;
    bool more = false;
    auto late = [&] { return more = more || now() - start > ANSWER_WITHIN; };
    for (Entry& e : job->entries)
    {
        if (retry && !e.error.empty() && !e.done()) { e.error.clear(); e.unsure = false; }
        if (!e.file.refused.empty() || !e.error.empty() || e.price || late()) continue;
        BDCommands::mustBeOn();
        try { e.price = priceOf(http, folder, e, s); }
        catch (const BDError& no) { e.error = no.what(); }
        if (!isOn()) e.error.clear(); // it was stopped, and that says nothing about the file
    }
    S32 total = 0;
    bool known = true;
    for (const Entry& e : job->entries)
    {
        if (e.price && *e.price < 0) known = false;
        else if (e.price) total += *e.price;
    }
    if (!check)
    {
        if (!known) throw BDError("Second Life hasn't said what uploads cost, so nothing was uploaded.");
        if (total > 0) throw BDError("Those cost L$" + std::to_string(total) + ". Programs only upload what is free, so nothing was uploaded.");
        const bool priced = !more;
        for (Entry& e : job->entries)
        {
            if (!priced || !e.file.refused.empty() || !e.error.empty() || e.done() || late()) continue;
            BDCommands::mustBeOn();
            try { send(http, folder, *job, e, s); }
            catch (const BDError& no) { e.error = no.what(); }
            if (!isOn() && !e.unsure) e.error.clear();
        }
        BDCommands::mustBeOn();
    }

    LLSD files = LLSD::emptyArray();
    S32 done = 0, not_done = 0;
    for (const Entry& e : job->entries)
    {
        LLSD a = e.file.told;
        a["name"] = e.file.name;
        a["kind"] = e.file.kind;
        if (e.price) a["price"] = *e.price < 0 ? LLSD("not known") : LLSD(*e.price);
        if (!e.file.refused.empty()) a["refused"] = e.file.refused;
        if (!e.error.empty()) a["error"] = e.error;
        if (!e.error.empty() && e.unsure) a["may_be_there"] = true;
        if (e.item.notNull()) { a["id"] = e.item; if (gInventory.getItem(e.item)) a["path"] = BDCommands::inventoryPath(e.item); }
        if (e.asset.notNull()) { a["asset"] = e.asset; ++done; }
        if (!e.file.refused.empty() || !e.error.empty()) ++not_done;
        files.append(a);
    }
    const std::string of = " of " + std::to_string(job->entries.size()) + (job->entries.size() == 1 ? " file" : " files");
    std::string said = check ? std::to_string(job->entries.size() - not_done) + of + " can be uploaded" : "uploaded " + std::to_string(done) + of;
    if (not_done) said += ", " + std::to_string(not_done) + " can't be or failed";
    if (more) said += ". There is more to do: call it again with the same folder";
    LLSD answer = LLSD().with("said", said).with("files", files).with("more", more);
    if (known) answer["total_price"] = total;
    return answer;
}
}

std::vector<BDCommand> BDCommands::uploading()
{
    BDCommand c;
    c.name = "upload";
    c.permission = BDPermission::Upload;
    c.changes = true;
    c.description = "Uploads files that another program on this computer made ready: textures, sounds, animations, mesh and PBR materials. Only what costs L$0: if anything has a price, nothing goes. "
                    "After about 40 seconds it answers with more: true. Call it again with the same folder until more is false: nothing is sent twice. `id` is the item's UUID, `asset` the UUID that scripts and materials use.";
    c.params = { { "prepared", "string", "The full path of the folder with upload.json, from the program that made the files ready.", true }, { "in", "string", "The inventory folder to put them in: path or UUID. Left out: Textures, Sounds, Animations, Objects or Materials, by kind." },
                 { "description", "string", "The items' description, at most 127 bytes." }, { "next_owner", "string", "What the next owner may do: copy, modify and transfer in any mix, or all (default: transfer)." },
                 { "check_only", "boolean", "Only say what would be uploaded, and what it costs." }, { "retry", "boolean", "Try the ones again that failed. Look in the folder first when it says may_be_there." } };
    c.run = [](const LLSD& args, const BDContext&) { return upload(args); };
    return { c };
}
