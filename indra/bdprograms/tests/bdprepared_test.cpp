/**
 * @file bdprepared_test.cpp
 * @brief Tests for BDPrepared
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

#include "../bdprepared.h"

#include "../bdcommand.h"

#include "llsdutil.h"

#include <tut/tut.hpp>

#include <functional>

namespace
{
const std::string STAND = "11111111-2222-3333-4444-555555555555";

std::string listed(const std::string& files, const std::string& format = "1") { return "{\"format\":" + format + ",\"files\":[" + files + "]}"; }

std::string refusal(const std::function<void()>& what)
{
    try { what(); }
    catch (const BDError& e) { return e.what(); }
    return "";
}
/// The beginning of a JPEG 2000 codestream
std::string picture(U32 width, U32 height, U32 left = 0, U32 top = 0)
{
    std::string bytes("\xff\x4f\xff\x51\x00\x2f\x00\x00", 8);
    for (const U32 one : { width, height, left, top }) for (int shift = 24; shift >= 0; shift -= 8) bytes += static_cast<char>(one >> shift & 0xff);
    return bytes;
}
LLSD binary(const std::string& bytes) { return LLSD(LLSD::Binary(bytes.begin(), bytes.end())); }
std::string wrong(const std::string& json) { return refusal([&] { BDPrepared::read(json); }); }
}

namespace tut
{
struct prepared_data {};
typedef test_group<prepared_data> prepared_group;
typedef prepared_group::object prepared_test;
prepared_group bdprepared("bdprepared");

template<> template<> void prepared_test::test<1>()
{
    set_test_name("reads the list");
    const auto files = BDPrepared::read(listed("{\"file\":\"C:/x/base.png\",\"name\":\"base\",\"kind\":\"texture\",\"width\":1024,\"height\":512,\"note\":\"scaled\",\"data\":\"0.bin\"},"
        "{\"file\":\"C:/x/m.gltf\",\"name\":\"m\",\"kind\":\"material\",\"data\":\"1.gltf\",\"textures\":[{\"slot\":\"base_color\",\"file\":0,\"stand_in\":\"" + STAND + "\"}]},"
        "{\"file\":\"C:/x/box.dae\",\"name\":\"box\",\"kind\":\"mesh\",\"data\":\"2.llsd\",\"price_data\":\"2.price.llsd\"},"
        "{\"file\":\"C:/x/bad.png\",\"refused\":\"it couldn't be read\"}"));
    ensure_equals("count", files.size(), size_t(4));
    ensure("texture", files[0].name == "base" && files[0].kind == "texture" && files[0].data == "0.bin" && files[0].width == 1024 && files[0].height == 512);
    ensure_equals("told", files[0].told["note"].asString(), "scaled");
    ensure("nothing about our own files", !files[0].told.has("data"));
    ensure("material", files[1].uses.size() == 1 && files[1].uses[0].file == 0 && files[1].uses[0].stand_in == STAND);
    ensure("mesh", files[2].data == "2.llsd" && !files[2].told.has("price_data"));
    ensure_equals("refused", files[3].refused, "it couldn't be read");
}

template<> template<> void prepared_test::test<2>()
{
    set_test_name("refuses a list that doesn't hold together");
    for (const char* no : { "", "[]", "{}", "{\"format\":1}", "{\"format\":1,\"files\":[]}" }) ensure(std::string("no list: ") + no, !wrong(no).empty());
    ensure("another format", !wrong(listed("{\"name\":\"a\",\"kind\":\"texture\",\"data\":\"0.bin\"}", "2")).empty());
    for (const char* path : { "", "../0.bin", "a/0.bin", "a\\\\0.bin", "C:0.bin", "..", ".", "0.bin\\u0000x" })
        ensure(std::string("outside the folder: ") + path, !wrong(listed("{\"name\":\"a\",\"kind\":\"texture\",\"width\":8,\"height\":8,\"data\":\"" + std::string(path) + "\"}")).empty());
    ensure("kind", !wrong(listed("{\"name\":\"a\",\"kind\":\"script\",\"data\":\"0.bin\"}")).empty());
    ensure("texture without a size", !wrong(listed("{\"name\":\"a\",\"kind\":\"texture\",\"data\":\"0.bin\"}")).empty());
    const std::string material = "{\"name\":\"m\",\"kind\":\"material\",\"data\":\"0.gltf\",\"textures\":[{\"slot\":\"normal\",\"file\":";
    ensure("texture that comes later", !wrong(listed(material + "0,\"stand_in\":\"" + STAND + "\"}]}")).empty());
    ensure("no such texture", !wrong(listed(material + "-1,\"stand_in\":\"" + STAND + "\"}]}")).empty());
    const std::string texture = "{\"name\":\"a\",\"kind\":\"texture\",\"width\":8,\"height\":8,\"data\":\"0.bin\"},", sound = "{\"name\":\"a\",\"kind\":\"sound\",\"data\":\"0.bin\"},";
    ensure("stand-in", !wrong(listed(texture + material + "0,\"stand_in\":\"x\"}]}")).empty());
    ensure("not a texture", !wrong(listed(sound + material + "0,\"stand_in\":\"" + STAND + "\"}]}")).empty());
}

template<> template<> void prepared_test::test<3>()
{
    set_test_name("a material whose texture was refused is refused");
    const auto files = BDPrepared::read(listed("{\"file\":\"bad.png\",\"name\":\"bad\",\"kind\":\"texture\",\"refused\":\"too small\"},"
        "{\"name\":\"m\",\"kind\":\"material\",\"data\":\"1.gltf\",\"textures\":[{\"slot\":\"normal\",\"file\":0,\"stand_in\":\"" + STAND + "\"}]}"));
    ensure("says why", files[1].refused.find("too small") != std::string::npos);
}

template<> template<> void prepared_test::test<4>()
{
    set_test_name("bytes begin as their kind has to");
    ensure("texture", BDPrepared::looksLike("texture", "\xff\x4f\xff\x51...."));
    ensure("png", !BDPrepared::looksLike("texture", "\x89PNG...."));
    ensure("sound", BDPrepared::looksLike("sound", "OggS...."));
    ensure("wav", !BDPrepared::looksLike("sound", "RIFF...."));
    ensure("animation", BDPrepared::looksLike("animation", std::string("\x01\x00\x00\x00\x04", 5)));
    ensure("bvh", !BDPrepared::looksLike("animation", "HIERARCHY"));
    ensure("empty", !BDPrepared::looksLike("texture", "") && !BDPrepared::looksLike("animation", ""));
}

template<> template<> void prepared_test::test<5>()
{
    set_test_name("a material gets the real textures");
    const LLUUID real("aaaaaaaa-0000-0000-0000-000000000001");
    ensure_equals("everywhere", BDPrepared::withTextures("[" + STAND + "," + STAND + "]", { { STAND, real } }), "[" + real.asString() + "," + real.asString() + "]");
    ensure("not in the text", !refusal([&] { BDPrepared::withTextures("[]", { { STAND, real } }); }).empty());
    ensure("no texture", !refusal([&] { BDPrepared::withTextures(STAND, { { STAND, LLUUID::null } }); }).empty());
}

template<> template<> void prepared_test::test<6>()
{
    set_test_name("only what is certainly free goes");
    auto free = [](const LLSD& price, bool must) { return !BDPrepared::mayNotSend(LLSD().with("upload_price", price), must); };
    ensure("free", free(0, true) && free(0, false) && free("0", true) && free(0.0, true));
    ensure("a fee", !free(10, true) && !free(10, false) && !free("10", false) && !free(0.4, false));
    ensure("less than nothing", !free(-1, false));
    ensure("not a number", !free("free", false) && !free("", true) && !free(LLSD::emptyMap(), false) && !free(false, false));
    ensure("not said, and it has to be", BDPrepared::mayNotSend(LLSD::emptyMap(), true).has_value() && !free(LLSD(), true));
    ensure("not said, and it may be", !BDPrepared::mayNotSend(LLSD::emptyMap(), false));
    ensure("says the price", BDPrepared::mayNotSend(LLSD().with("upload_price", 10), true)->find("L$10") != std::string::npos);
}

template<> template<> void prepared_test::test<7>()
{
    set_test_name("Second Life's reason");
    ensure("none", !BDPrepared::refusal(LLSD().with("state", "upload")));
    ensure_equals("message", *BDPrepared::refusal(LLSD().with("error", LLSD().with("message", "Too many faces"))), "Too many faces");
    ensure_equals("detail", *BDPrepared::refusal(LLSD().with("error", LLSD().with("message", "Bad mesh").with("errors", llsd::array(LLSD().with("message", "no hull"))))), "Bad mesh (no hull)");
    ensure_equals("top", *BDPrepared::refusal(LLSD().with("state", "error").with("message", "No")), "No");
    ensure("only a state", BDPrepared::refusal(LLSD().with("state", "failure")).has_value());
}

template<> template<> void prepared_test::test<8>()
{
    set_test_name("a picture's own size");
    ensure("size", BDPrepared::sizeOf(picture(2048, 1024) + "more") == std::make_pair(2048, 1024));
    ensure("its place counts", BDPrepared::sizeOf(picture(520, 260, 8, 4)) == std::make_pair(512, 256));
    ensure("too short", !BDPrepared::sizeOf(picture(512, 512).substr(0, 20)));
    ensure("no size", !BDPrepared::sizeOf(picture(0, 512)) && !BDPrepared::sizeOf(picture(8, 8, 8, 0)) && !BDPrepared::sizeOf(picture(0xffffffff, 8)));
    ensure("not one", !BDPrepared::sizeOf("\x89PNG" + std::string(40, 'x')));
}

template<> template<> void prepared_test::test<9>()
{
    set_test_name("a mesh is priced by what is sent");
    const LLSD bare = LLSD().with("mesh_list", llsd::array(binary("m"))).with("texture_list", LLSD::emptyArray()).with("metric", "MUT_Unspecified");
    ensure("without textures", llsd_equals(BDPrepared::toPrice(bare), bare));
    LLSD whole = bare;
    whole["texture_list"] = llsd::array(binary(picture(2048, 1024)), binary(picture(64, 32)));
    whole["texture_info"] = llsd::array(LLSD().with("width", 8).with("height", 8)); // what it claims doesn't count
    const LLSD asked = BDPrepared::toPrice(whole);
    ensure("the mesh itself", llsd_equals(asked["mesh_list"], bare["mesh_list"]) && asked["metric"].asString() == "MUT_Unspecified");
    ensure("no textures", asked["texture_list"].size() == 2 && asked["texture_list"][0].isBinary() && asked["texture_list"][0].asBinary().empty());
    ensure("their sizes", asked["texture_info"].size() == 2 && asked["texture_info"][0]["width"].asInteger() == 2048 && asked["texture_info"][0]["height"].asInteger() == 1024 && asked["texture_info"][1]["width"].asInteger() == 64);
    whole["texture_list"].append(binary("RIFF"));
    ensure("not a picture", !refusal([&] { BDPrepared::toPrice(whole); }).empty());
}
}
