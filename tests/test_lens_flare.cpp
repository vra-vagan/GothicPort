#include "test.h"

#include "gp/effects.h"
#include "gp/lens_flare.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>
#include <string>

namespace {

std::span<const std::byte> bytes(const std::string& text) {
    return std::as_bytes(std::span(text.data(), text.size()));
}

}

GP_TEST(lens_flare_presets_parse) {
    const std::string text =
        "ZenGin Archive\nver 0\nASCII\nsaveGame 0\nobjects 0\nEND\n\n"
        "[LensFlareFXList % 0 0]\n"
        "\t[% zCLensFlareFX 0 0]\n\t\tname=string:TorchFX01\n\t\tnumFlares=int:1\n"
        "\t\t[% % 0 0]\n\t\t\ttexName=string:zflare1.tga\n\t\t\ttype=enum;FT_CORONA;FT_GLOW;FT_FLARE:1 \n"
        "\t\t\tsize=float:0.5\n\t\t\talpha=float:80\n\t\t\trangeMin=float:0\n\t\t\trangeMax=float:4500\n"
        "\t\t\tposScale=float:0.0\n\t\t\tfadeScale=float:0\n\t\t[]\n\t\tfadeScale=float:0\n\t[]\t\n"
        "\t[% zCLensFlareFX 0 0]\n\t\tname=string:ZSUN_FLARE\n\t\tnumFlares=int:1\n"
        "\t\t[% % 0 0]\n\t\t\ttexName=string:sun_02.tga\n\t\t\ttype=enum;FT_CORONA;FT_GLOW;FT_FLARE:2\n"
        "\t\t\tsize=float:2.5\n\t\t\talpha=float:255\n\t\t[]\n\t[]\n[]\n";
    std::vector<gp::LensFlareFxDef> fx;
    std::string error;
    GP_REQUIRE(gp::parse_lens_flares(bytes(text), fx, &error));
    GP_REQUIRE(fx.size() == 2);
    GP_CHECK(fx[0].name == "TORCHFX01" && fx[0].visibility == gp::LensFlareVisibility::GlowOnly);
    GP_REQUIRE(fx[0].flares.size() == 1);
    const gp::LensFlareDef& glow = fx[0].flares[0];
    GP_CHECK(glow.texture == "ZFLARE1.TGA" && glow.type == gp::LensFlareType::Glow);
    GP_CHECK(glow.size == 50.0f && glow.alpha == 80.0f && glow.range_max == 4500.0f);
    GP_CHECK(fx[1].visibility == gp::LensFlareVisibility::Always && fx[1].flares[0].size == 100.0f);

    GP_CHECK(gp::lens_flare_alpha(glow, 0) == 0 && gp::lens_flare_alpha(glow, 4500) == 0);
    GP_CHECK(std::abs(gp::lens_flare_alpha(glow, 2250) - 160.0f) < 0.01f);
    GP_CHECK(std::abs(gp::lens_flare_alpha(glow, 750) - 80.0f) < 0.01f);
    GP_CHECK(std::abs(gp::sun_flare_alpha(1.0f, 1.0f, 0) - 100.0f) < 0.01f && gp::sun_flare_alpha(0.5f, 1.0f, 0) == 0);
    GP_CHECK(gp::sun_flare_alpha(1.0f, 0.1f, 0) == 0 && std::abs(gp::sun_flare_alpha(1.0f, 1.0f, 0.5f) - 50.0f) < 0.01f);
    gp::LensFlareDef bright = glow;
    bright.alpha = 200;
    GP_CHECK(gp::lens_flare_alpha(bright, 2250) == 255.0f);
}

GP_TEST(integration_gothic1_lens_flares) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    std::vector<gp::LensFlareFxDef> presets;
    std::string error;
    GP_REQUIRE(gp::read_lens_flares(dir, presets, &error));
    GP_CHECK(presets.size() == 7);
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("WORLD.ZEN"), world));
    gp::EffectScene scene;
    gp::build_effects(world, vfs, nullptr, scene, &presets);
    GP_CHECK(scene.flares.size() > 350 && scene.stats.missing_flares == 0);
    GP_CHECK(scene.flare_fx.size() == scene.flare_sprites.size());
    GP_REQUIRE(scene.sun_flare >= 0);
    GP_CHECK(scene.flare_fx[scene.sun_flare].name == "ZSUN_FLARE" && scene.flare_fx[scene.sun_flare].flares.size() == 7);
}
