/**
 * @file bdpictures.cpp
 * @brief Textures as pictures for programs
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

#include "bdpictures.h"

#include "bdcommand.h"
#include "bdwait.h"

#include "llavatarappearancedefines.h"
#include "llbase64.h"
#include "llimagepng.h"
#include "llviewerinventory.h"
#include "llviewertexture.h"
#include "rlvactions.h"

namespace
{
constexpr S32 MOST = 1024, USUAL = 512;

struct Loaded
{
    S32 most = 0, width = 0, height = 0, level = -1;
    LLPointer<LLImageRaw> image;
    bool done = false;
};

/// The viewer may call this long after the command has given up, so what it holds is shared.
void onLoaded(bool success, LLViewerFetchedTexture* texture, LLImageRaw* raw, LLImageRaw*, S32 level, bool last, void* data)
{
    auto* shared = static_cast<std::shared_ptr<Loaded>*>(data);
    Loaded& to = **shared;
    if (success && raw && raw->getWidth() > 0 && raw->getHeight() > 0 && shared->use_count() > 1)
    {
        const S32 longer = llmax(raw->getWidth(), raw->getHeight());
        const F32 smaller = longer > to.most ? static_cast<F32>(to.most) / longer : 1.f;
        to.image = raw->scaled(llmax(1, ll_round(raw->getWidth() * smaller)), llmax(1, ll_round(raw->getHeight() * smaller)));
        to.width = texture->getFullWidth();
        to.height = texture->getFullHeight();
        to.level = level;
    }
    if (last || !success)
    {
        to.done = true;
        delete shared;
    }
}
}

bool BDPictures::maySave(const LLViewerInventoryItem* item)
{
    return item && item->checkPermissionsSet(PERM_ITEM_UNRESTRICTED);
}

LLSD BDPictures::picture(const LLUUID& texture_id, S32 wanted, bool may_save)
{
    if (!RlvActions::canPreviewTextures()) throw BDError("RLV doesn't allow looking at textures.");
    if (texture_id.isNull()) throw BDError("Second Life doesn't tell the viewer which picture that is.");
    if (LLAvatarAppearanceDefines::LLAvatarAppearanceDictionary::isBakedImageId(texture_id)) throw BDError("That face shows a part of the avatar's own skin, not a picture.");
    const auto loaded = std::make_shared<Loaded>();
    const S32 most = may_save ? MOST : TO_LOOK_AT;
    loaded->most = wanted > 0 ? llclamp(wanted, 16, most) : llmin(USUAL, most);
    LLPointer<LLViewerFetchedTexture> texture = LLViewerTextureManager::getFetchedTexture(texture_id, FTT_DEFAULT, true, LLGLTexture::BOOST_PREVIEW);
    if (texture->isMissingAsset()) throw BDError("Second Life doesn't have that picture.");
    texture->forceToSaveRawImage(0);
    texture->setLoadedCallback(onLoaded, 0, true, false, new std::shared_ptr<Loaded>(loaded), nullptr);
    bdWaitFor(30.f, [&] { texture->addTextureStats(static_cast<F32>(MOST * MOST)); return loaded->done; });
    if (loaded->image.isNull()) throw BDError(loaded->done ? "Second Life doesn't have that picture." : "The picture didn't come in time. Try again.");
    LLPointer<LLImagePNG> png = new LLImagePNG;
    if (!png->encode(loaded->image, 0.f)) throw BDError("That picture can't be shown.");
    LLSD a = LLSD().with("width", loaded->image->getWidth()).with("height", loaded->image->getHeight())
        .with("size", LLSD().with("width", loaded->width).with("height", loaded->height))
        .with("image", LLSD().with("mime_type", "image/png").with("data", LLBase64::encode(png->getData(), png->getDataSize())));
    if (!loaded->done && loaded->level > 0) a["not_sharp_yet"] = true;
    return a;
}
