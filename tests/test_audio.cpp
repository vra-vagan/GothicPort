#include "test.h"

#include "gp/audio.h"
#include "gp/model_script.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

void append(std::vector<std::byte>& out, const void* data, size_t size) {
    const auto* bytes = static_cast<const std::byte*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

void append_u32(std::vector<std::byte>& out, uint32_t value) { append(out, &value, 4); }
void append_u16(std::vector<std::byte>& out, uint16_t value) { append(out, &value, 2); }

std::vector<std::byte> build_wav(uint16_t format, uint16_t channels, uint32_t rate, uint16_t bits,
                                 uint16_t block_align, const std::vector<std::byte>& payload) {
    std::vector<std::byte> fmt;
    append_u16(fmt, format);
    append_u16(fmt, channels);
    append_u32(fmt, rate);
    append_u32(fmt, rate * block_align);
    append_u16(fmt, block_align);
    append_u16(fmt, bits);
    if (format != 1) {
        append_u16(fmt, 2);
        append_u16(fmt, uint16_t((block_align - 4 * channels) * 2 / channels + 1));
    }
    std::vector<std::byte> out;
    append(out, "RIFF", 4);
    append_u32(out, uint32_t(4 + 8 + fmt.size() + 8 + payload.size()));
    append(out, "WAVE", 4);
    append(out, "fmt ", 4);
    append_u32(out, uint32_t(fmt.size()));
    out.insert(out.end(), fmt.begin(), fmt.end());
    append(out, "data", 4);
    append_u32(out, uint32_t(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

gp::SoundSource point_source(const char* name, gp::Vec3 position, float radius) {
    gp::SoundSource source;
    source.name = name;
    source.position = position;
    source.radius = radius;
    source.zone.min = {position.x - radius, position.y - radius, position.z - radius};
    source.zone.max = {position.x + radius, position.y + radius, position.z + radius};
    return source;
}

const gp::SoundCommand* command_for(const gp::SoundWorld& world, uint32_t voice) {
    const gp::SoundCommand* found = nullptr;
    for (const gp::SoundCommand& command : world.commands()) {
        if (command.voice == voice) found = &command;
    }
    return found;
}

size_t playing(const gp::SoundWorld& world) {
    std::set<uint32_t> voices;
    for (const gp::SoundCommand& command : world.commands()) {
        if (command.kind == gp::SoundCommandKind::Stop) {
            voices.erase(command.voice);
        } else {
            voices.insert(command.voice);
        }
    }
    return voices.size();
}

bool near(float a, float b, float eps = 0.001f) { return std::fabs(a - b) < eps; }

}

GP_TEST(wav_decodes_16_and_8_bit_pcm) {
    std::vector<std::byte> payload;
    for (int i = 0; i < 8; ++i) {
        const int16_t left = int16_t(i * 1000);
        const int16_t right = int16_t(-i * 1000);
        append(payload, &left, 2);
        append(payload, &right, 2);
    }
    gp::AudioClip clip;
    std::string error;
    GP_REQUIRE(gp::decode_wav(build_wav(1, 2, 22050, 16, 4, payload), clip, &error));
    GP_CHECK(clip.sample_rate == 22050 && clip.channels == 2);
    GP_CHECK(clip.frames() == 8 && near(clip.duration(), 8.0f / 22050.0f, 1e-6f));
    GP_CHECK(clip.samples[2] == 1000 && clip.samples[3] == -1000);

    std::vector<std::byte> bytes;
    for (int i = 0; i < 4; ++i) {
        const uint8_t value = uint8_t(128 + i * 10);
        append(bytes, &value, 1);
    }
    gp::AudioClip eight;
    GP_REQUIRE(gp::decode_wav(build_wav(1, 1, 11025, 8, 1, bytes), eight, &error));
    GP_CHECK(eight.frames() == 4 && eight.samples[0] == 0 && eight.samples[1] == 2560);

    gp::AudioClip broken;
    GP_CHECK(!gp::decode_wav(std::span<const std::byte>{}, broken, &error));
    GP_CHECK(!gp::decode_wav(build_wav(7, 1, 22050, 8, 1, bytes), broken, &error));
}

GP_TEST(wav_decodes_ima_adpcm_block) {
    constexpr uint16_t kBlock = 36;
    std::vector<std::byte> payload;
    const int16_t predictor = 1234;
    append(payload, &predictor, 2);
    const uint8_t index = 7;
    const uint8_t pad = 0;
    append(payload, &index, 1);
    append(payload, &pad, 1);
    for (int i = 0; i < kBlock - 4; ++i) {
        const uint8_t nibbles = uint8_t(0x04 | (0x0C << 4));
        append(payload, &nibbles, 1);
    }
    gp::AudioClip clip;
    std::string error;
    GP_REQUIRE(gp::decode_wav(build_wav(17, 1, 44100, 4, kBlock, payload), clip, &error));
    GP_CHECK(clip.channels == 1 && clip.sample_rate == 44100);
    GP_CHECK(clip.frames() == size_t(1 + (kBlock - 4) * 2));
    GP_CHECK(clip.samples[0] == predictor);
    GP_CHECK(clip.samples[1] > predictor && clip.samples[2] < clip.samples[1]);
}

GP_TEST(sound_distance_gain_falls_to_zero_at_the_radius) {
    GP_CHECK(gp::distance_gain({0, 0, 0}, 1000) == 1.0f);
    GP_CHECK(gp::distance_gain({300, 0, 0}, 1000) == 1.0f);
    GP_CHECK(gp::distance_gain({1100, 0, 0}, 1000) == 0.0f);
    GP_CHECK(gp::distance_gain({2000, 0, 0}, 1000) == 0.0f);
    GP_CHECK(gp::distance_gain({1e9f, 0, 0}, 0) == 1.0f);
    const float a = gp::distance_gain({400, 0, 0}, 1000);
    const float b = gp::distance_gain({800, 0, 0}, 1000);
    GP_CHECK(a > b && b > 0);
}

GP_TEST(sound_world_pans_and_fades_by_distance) {
    gp::SoundWorld world;
    world.set_sources({point_source("RIGHT.WAV", {1000, 0, 0}, 4000), point_source("FAR.WAV", {0, 0, 40000}, 4000)});
    world.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    world.update(1.0f, 12.0f);
    GP_REQUIRE(playing(world) == 1);
    const gp::SoundCommand& first = world.commands().front();
    GP_CHECK(first.kind == gp::SoundCommandKind::Start);
    GP_CHECK(first.file == "RIGHT.WAV" && first.loop);
    GP_CHECK(first.pan > 0.9f);
    GP_CHECK(world.stats().audible == 1);

    world.set_listener({2000, 0, 0}, {0, 0, 1}, {0, 1, 0});
    world.update(1.0f, 12.0f);
    const gp::SoundCommand* moved = command_for(world, first.voice);
    GP_REQUIRE(moved != nullptr);
    GP_CHECK(moved->pan < -0.9f);

    world.set_listener({9000, 0, 0}, {0, 0, 1}, {0, 1, 0});
    for (int frame = 0; frame < 20; ++frame) world.update(0.05f, 12.0f);
    GP_CHECK(world.stats().voices == 0 && world.stats().audible == 0);
}

GP_TEST(sound_world_daytime_sources_switch_name) {
    gp::SoundSource source = point_source("DAY.WAV", {0, 0, 0}, 2000);
    source.name_night = "NIGHT.WAV";
    source.daytime = true;
    source.start_hour = 6;
    source.end_hour = 20;
    gp::SoundWorld world;
    world.set_sources({source});
    world.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    world.update(0.5f, 12.0f);
    GP_REQUIRE(!world.commands().empty());
    GP_CHECK(world.commands().front().file == "DAY.WAV");

    gp::SoundSource silent = source;
    silent.name_night.clear();
    gp::SoundWorld quiet;
    quiet.set_sources({silent});
    quiet.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    quiet.update(0.5f, 23.0f);
    GP_CHECK(playing(quiet) == 0);

    gp::SoundSource wrapping = source;
    wrapping.start_hour = 20;
    wrapping.end_hour = 6;
    gp::SoundWorld night;
    night.set_sources({wrapping});
    night.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    night.update(0.5f, 23.0f);
    GP_REQUIRE(!night.commands().empty());
    GP_CHECK(night.commands().front().file == "DAY.WAV");
    night.update(0.5f, 12.0f);
    bool switched = false;
    for (const gp::SoundCommand& command : night.commands()) {
        if (command.kind == gp::SoundCommandKind::Start && command.file == "NIGHT.WAV") switched = true;
    }
    GP_CHECK(switched);
}

GP_TEST(sound_world_keeps_the_loudest_sources_within_the_voice_limit) {
    std::vector<gp::SoundSource> sources;
    for (int i = 0; i < 8; ++i) {
        sources.push_back(point_source("S.WAV", {float(i) * 400.0f, 0, 0}, 20000));
    }
    gp::SoundWorld world;
    world.set_max_voices(3);
    world.set_sources(std::move(sources));
    world.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    world.update(1.0f, 12.0f);
    GP_CHECK(playing(world) == 3);
    GP_CHECK(world.stats().audible == 8 && world.stats().starved == 5);
}

GP_TEST(sound_world_plays_one_shots_and_stops_them_when_asked) {
    gp::SoundWorld world;
    world.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    const uint32_t voice = world.play("HIT.WAV", {0, 0, 100}, 2000);
    GP_REQUIRE(voice != 0);
    world.update(1.0f / 60.0f, 12.0f);
    GP_REQUIRE(!world.commands().empty());
    GP_CHECK(world.commands().front().kind == gp::SoundCommandKind::Start);
    GP_CHECK(world.commands().front().file == "HIT.WAV" && !world.commands().front().loop);
    world.stop(voice);
    bool stopped = false;
    for (int frame = 0; frame < 20; ++frame) {
        world.update(1.0f / 60.0f, 12.0f);
        for (const gp::SoundCommand& command : world.commands()) {
            if (command.kind == gp::SoundCommandKind::Stop && command.voice == voice) stopped = true;
        }
    }
    GP_CHECK(stopped && world.stats().voices == 0);
    GP_CHECK(world.play("TOOFAR.WAV", {0, 0, 100000}, 2000) == 0);
}

GP_TEST(sound_world_plays_interface_and_speech_without_distance) {
    gp::SoundWorld world;
    world.set_listener({1000, 0, 0}, {0, 0, 1}, {0, 1, 0});
    const uint32_t click = world.play_interface("INV_OPEN");
    GP_REQUIRE(click != 0);
    const uint32_t line = world.play_speech("DIA_TEST.WAV", {1000, 0, 100000}, 1.0f);
    GP_REQUIRE(line != 0);
    GP_CHECK(world.playing(line));
    world.update(1.0f / 60.0f, 12.0f);
    bool interface_started = false;
    bool speech_started = false;
    for (const gp::SoundCommand& command : world.commands()) {
        if (command.kind != gp::SoundCommandKind::Start) continue;
        if (command.file == "INV_OPEN.WAV") {
            interface_started = true;
            GP_CHECK(!command.positional);
            GP_CHECK(command.pan == 0.0f);
        }
        if (command.file == "DIA_TEST.WAV") {
            speech_started = true;
            GP_CHECK(command.gain > 0.0f);
        }
    }
    GP_CHECK(interface_started);
    GP_CHECK(speech_started);
    bool ended = false;
    for (int frame = 0; frame < 200 && !ended; ++frame) {
        world.update(1.0f / 60.0f, 12.0f);
        for (const gp::SoundCommand& command : world.commands()) {
            if (command.kind == gp::SoundCommandKind::Stop && command.voice == line) ended = true;
        }
    }
    GP_CHECK(ended);
    GP_CHECK(!world.playing(line));
}

GP_TEST(step_sound_names_follow_the_material_group) {
    GP_CHECK(gp::step_sound_name("RUN", gp::MaterialGroup::Earth) == "RUN_EARTH");
    GP_CHECK(gp::step_sound_name("turn", gp::MaterialGroup::Water) == "TURN_WATER");
    GP_CHECK(gp::step_sound_name("RUN", gp::MaterialGroup::Undefined) == "RUN_UNDEF");
    GP_CHECK(std::string(gp::material_group_name(gp::MaterialGroup::Snow)) == "SNOW");
    GP_CHECK(std::string(gp::material_group_name(gp::MaterialGroup::None)) == "UNDEF");
}

GP_TEST(integration_gothic2_sfx_table) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::SfxTable table;
    std::string error;
    GP_REQUIRE(table.load(dir, &error));
    GP_CHECK(table.size() > 1500);

    const gp::SfxDefinition* step = table.find("run_earth");
    GP_REQUIRE(step != nullptr);
    GP_CHECK(step->file == "STEP_EARTH_01.WAV");
    GP_CHECK(step->variant_count == 8);
    GP_CHECK(near(step->volume, 20.0f / 127.0f));
    GP_CHECK(!step->loop && step->loop_end == -1);

    const gp::SfxDefinition* variant = table.find("RUN_EARTH_A3");
    GP_REQUIRE(variant != nullptr);
    GP_CHECK(variant->variant_count == 1);

    uint32_t random = 12345;
    std::set<std::string> picked;
    for (int i = 0; i < 200; ++i) {
        const gp::SfxDefinition* choice = table.pick("RUN_EARTH", random);
        GP_REQUIRE(choice != nullptr);
        picked.insert(choice->name);
    }
    GP_CHECK(picked.size() == 8 && picked.count("RUN_EARTH") == 1 && picked.count("RUN_EARTH_A7") == 1);

    GP_CHECK(table.find("NO_SUCH_SOUND") == nullptr);
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    size_t missing = 0;
    for (const gp::SfxDefinition& sfx : table.entries()) {
        if (!sfx.file.empty() && !vfs.find(sfx.file)) ++missing;
    }
    GP_CHECK(missing * 5 < table.size());
}

GP_TEST(integration_gothic2_decodes_sfx_and_speech) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::SfxTable table;
    std::string error;
    GP_REQUIRE(table.load(dir, &error));

    size_t decoded = 0;
    size_t failed = 0;
    for (const char* name : {"RUN_EARTH", "TORCH_BURN", "FIRE_MEDIUM", "OW_RAVEN", "ENV_WATER_COAST", "LEVELUP"}) {
        const gp::SfxDefinition* sfx = table.find(name);
        GP_REQUIRE(sfx != nullptr);
        const auto data = vfs.read(sfx->file);
        GP_REQUIRE(!data.empty());
        gp::AudioClip clip;
        if (!gp::decode_wav(data, clip, &error)) {
            ++failed;
            continue;
        }
        ++decoded;
        GP_CHECK(clip.channels >= 1 && clip.channels <= 2);
        GP_CHECK(clip.sample_rate >= 11025 && clip.sample_rate <= 48000);
        GP_CHECK(clip.duration() > 0.05f && clip.duration() < 60.0f);
    }
    GP_CHECK(decoded == 6 && failed == 0);

    const auto speech = vfs.read("SVM_16_HELP.WAV");
    GP_REQUIRE(!speech.empty());
    gp::AudioClip voice;
    GP_REQUIRE(gp::decode_wav(speech, voice, &error));
    GP_CHECK(voice.channels == 1 && voice.sample_rate == 44100);
    GP_CHECK(voice.frames() > speech.size());
    int32_t peak = 0;
    for (int16_t sample : voice.samples) peak = std::max(peak, std::abs(int32_t(sample)));
    GP_CHECK(peak > 4000);
}

GP_TEST(integration_gothic2_world_sound_sources) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    std::string error;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world, &error));
    const std::vector<gp::SoundSource> sources = gp::collect_sound_sources(world.vobs);
    GP_CHECK(sources.size() > 400);

    gp::SfxTable table;
    GP_REQUIRE(table.load(dir, &error));
    size_t loops = 0;
    size_t daytime = 0;
    size_t unresolved = 0;
    for (const gp::SoundSource& source : sources) {
        GP_CHECK(!source.name.empty() && source.radius > 0);
        loops += source.mode == gp::SoundMode::Loop;
        daytime += source.daytime;
        if (!table.find(source.name) && !vfs.find(source.name + ".WAV")) ++unresolved;
    }
    GP_CHECK(loops > 300);
    GP_CHECK(daytime > 10 && daytime < sources.size());
    GP_CHECK(unresolved <= 2);

    const gp::SoundSource* torch = nullptr;
    for (const gp::SoundSource& source : sources) {
        if (source.name == "TORCH_BURN") torch = &source;
    }
    GP_REQUIRE(torch != nullptr);
    GP_CHECK(torch->mode == gp::SoundMode::Loop && near(torch->radius, 600.0f) && near(torch->volume, 1.0f));

    auto sfx = std::make_shared<gp::SfxTable>();
    GP_REQUIRE(sfx->load(dir, &error));
    gp::SoundWorld sound;
    sound.set_sfx(sfx);
    sound.set_sources(sources);
    sound.set_listener({30137, 5163, -14487}, {0, 0, 1}, {0, 1, 0});
    for (int frame = 0; frame < 30; ++frame) sound.update(1.0f / 30.0f, 12.0f);
    GP_CHECK(sound.stats().audible >= 3 && sound.stats().voices >= 3);
    bool fire = false;
    for (const gp::SoundCommand& command : sound.commands()) {
        if (command.file == "FIRE_MEDIUM01.WAV" && command.loop && command.gain > 0.5f) fire = true;
    }
    GP_CHECK(fire);
}

GP_TEST(integration_gothic2_animation_sound_events) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    const auto data = vfs.read("HUMANS.MSB");
    GP_REQUIRE(!data.empty());
    gp::ModelScript script;
    std::string error;
    GP_REQUIRE(gp::parse_model_script(data, script, &error));

    const gp::ScriptAnimation* run = script.find("S_RUNL");
    GP_REQUIRE(run != nullptr);
    size_t ground = 0;
    for (const gp::ScriptEvent& event : run->events) {
        if (event.type != "*EVENTSFXGRND") continue;
        ++ground;
        GP_CHECK(event.slot == "RUN");
        GP_CHECK(near(event.range, 1000.0f));
        GP_CHECK(event.empty_slot);
    }
    GP_CHECK(ground == 2);

    const gp::ScriptAnimation* fall = script.find("T_FALL_2_FALLEN");
    GP_REQUIRE(fall != nullptr);
    bool thud = false;
    for (const gp::ScriptEvent& event : fall->events) {
        if (event.type == "*EVENTSFX" && event.slot == "M_FALL_SMALL" && near(event.range, 2500.0f)) thud = true;
    }
    GP_CHECK(thud);

    size_t sfx = 0;
    size_t grnd = 0;
    size_t tags = 0;
    for (const gp::ScriptAnimation& animation : script.animations) {
        for (const gp::ScriptEvent& event : animation.events) {
            sfx += event.type == "*EVENTSFX";
            grnd += event.type == "*EVENTSFXGRND";
            tags += event.type.rfind("DEF_", 0) == 0;
        }
    }
    GP_CHECK(sfx == 129 && grnd == 122 && tags > 100);

    gp::SfxTable table;
    GP_REQUIRE(table.load(dir, &error));
    for (gp::MaterialGroup group : {gp::MaterialGroup::Earth, gp::MaterialGroup::Stone, gp::MaterialGroup::Wood,
                                    gp::MaterialGroup::Metal, gp::MaterialGroup::Water, gp::MaterialGroup::Undefined}) {
        GP_CHECK(table.find(gp::step_sound_name("RUN", group)) != nullptr);
        GP_CHECK(table.find(gp::step_sound_name("SNEAK", group)) != nullptr);
    }
}

GP_TEST(integration_gothic2_step_sounds_use_the_ground_material) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    auto sfx = std::make_shared<gp::SfxTable>();
    std::string error;
    GP_REQUIRE(sfx->load(dir, &error));
    gp::SoundWorld world;
    world.set_sfx(sfx);
    world.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    world.set_ground_material([](const gp::Vec3& point) {
        return point.x < 0 ? gp::MaterialGroup::Wood : gp::MaterialGroup::Stone;
    });
    GP_REQUIRE(world.play_step("RUN", {-100, 0, 0}, 1000) != 0);
    world.update(1.0f / 60.0f, 12.0f);
    GP_REQUIRE(!world.commands().empty());
    GP_CHECK(world.commands().front().sfx.rfind("RUN_WOOD", 0) == 0);
    GP_CHECK(world.commands().front().file.rfind("STEP_WOOD", 0) == 0);

    world.stop_all();
    world.update(1.0f / 60.0f, 12.0f);
    GP_REQUIRE(world.play_step("RUN", {100, 0, 0}, 1000) != 0);
    world.update(1.0f / 60.0f, 12.0f);
    bool stone = false;
    for (const gp::SoundCommand& command : world.commands()) {
        if (command.kind == gp::SoundCommandKind::Start && command.sfx.rfind("RUN_STONE", 0) == 0) stone = true;
    }
    GP_CHECK(stone);

    gp::SoundWorld snow;
    snow.set_sfx(sfx);
    snow.set_listener({0, 0, 0}, {0, 0, 1}, {0, 1, 0});
    snow.set_ground_material([](const gp::Vec3&) { return gp::MaterialGroup::Snow; });
    GP_REQUIRE(snow.play_step("RUN", {0, 0, 100}, 1000) != 0);
    snow.update(1.0f / 60.0f, 12.0f);
    GP_REQUIRE(!snow.commands().empty());
    GP_CHECK(snow.commands().front().sfx.rfind("RUN_UNDEF", 0) == 0);
}
