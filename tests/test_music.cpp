#include "test.h"

#include "gp/audio.h"
#include "gp/dls.h"
#include "gp/mapped_file.h"
#include "gp/music.h"
#include "gp/sgt.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

void put(std::vector<std::byte>& out, const void* data, size_t size) {
    const auto* bytes = static_cast<const std::byte*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

void put_u32(std::vector<std::byte>& out, uint32_t value) { put(out, &value, 4); }
void put_u16(std::vector<std::byte>& out, uint16_t value) { put(out, &value, 2); }
void put_i16(std::vector<std::byte>& out, int16_t value) { put(out, &value, 2); }
void put_u8(std::vector<std::byte>& out, uint8_t value) { put(out, &value, 1); }

std::vector<std::byte> build_ms_adpcm(uint16_t block_align, const std::vector<std::byte>& payload) {
    static const int16_t coefficients[14] = {256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232};
    std::vector<std::byte> fmt;
    put_u16(fmt, 2);
    put_u16(fmt, 1);
    put_u32(fmt, 22050);
    put_u32(fmt, 22050);
    put_u16(fmt, block_align);
    put_u16(fmt, 4);
    put_u16(fmt, 32);
    put_u16(fmt, uint16_t((block_align - 7) * 2 + 2));
    put_u16(fmt, 7);
    for (int16_t value : coefficients) put_i16(fmt, value);
    std::vector<std::byte> out;
    put(out, "RIFF", 4);
    put_u32(out, uint32_t(4 + 8 + fmt.size() + 8 + payload.size()));
    put(out, "WAVE", 4);
    put(out, "fmt ", 4);
    put_u32(out, uint32_t(fmt.size()));
    out.insert(out.end(), fmt.begin(), fmt.end());
    put(out, "data", 4);
    put_u32(out, uint32_t(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

gp::DmChord gothic_chord() {
    gp::DmChord chord;
    chord.chord_pattern = 0x00000091u;
    chord.scale_pattern = 0x00AB5AB5u;
    chord.chord_root = 12;
    chord.scale_root = 0;
    return chord;
}

gp::MusicZone make_zone(const char* name, float x0, float x1, int32_t priority) {
    gp::MusicZone zone;
    zone.name = name;
    zone.prefix = gp::music_theme_prefix(name);
    zone.box.min = gp::Vec3{x0, -1000, -1000};
    zone.box.max = gp::Vec3{x1, 1000, 1000};
    zone.priority = priority;
    return zone;
}

float peak_of(const std::vector<float>& buffer) {
    float peak = 0;
    for (float value : buffer) peak = std::max(peak, std::fabs(value));
    return peak;
}

double rms_of(const std::vector<float>& buffer) {
    double sum = 0;
    for (float value : buffer) sum += double(value) * double(value);
    return buffer.empty() ? 0 : std::sqrt(sum / double(buffer.size()));
}

}

GP_TEST(ms_adpcm_decodes_a_block_header_and_nibbles) {
    std::vector<std::byte> payload;
    put_u8(payload, 0);
    put_i16(payload, 16);
    put_i16(payload, 100);
    put_i16(payload, 50);
    for (int i = 0; i < 9; ++i) put_u8(payload, 0);
    const std::vector<std::byte> wav = build_ms_adpcm(16, payload);
    gp::AudioClip clip;
    std::string error;
    GP_REQUIRE(gp::decode_wav(wav, clip, &error));
    GP_CHECK(clip.sample_rate == 22050);
    GP_CHECK(clip.channels == 1);
    GP_REQUIRE(clip.samples.size() == 20);
    GP_CHECK(clip.samples[0] == 50);
    GP_CHECK(clip.samples[1] == 100);
    GP_CHECK(clip.samples[2] == 100);
    GP_CHECK(clip.samples[19] == 100);

    gp::WaveFormat format;
    format.format = 2;
    format.channels = 1;
    format.sample_rate = 22050;
    format.block_align = 16;
    format.bits = 4;
    GP_CHECK(gp::wave_frame_count(format, payload.size()) == 20);
}

GP_TEST(wav_duration_matches_the_decoded_clip) {
    std::vector<std::byte> payload;
    put_u8(payload, 0);
    put_i16(payload, 16);
    put_i16(payload, 0);
    put_i16(payload, 0);
    for (int i = 0; i < 9; ++i) put_u8(payload, 0);
    const std::vector<std::byte> wav = build_ms_adpcm(16, payload);
    gp::AudioClip clip;
    GP_REQUIRE(gp::decode_wav(wav, clip));
    float seconds = 0;
    GP_REQUIRE(gp::wav_duration(wav, seconds));
    GP_CHECK(std::fabs(seconds - clip.duration()) < 0.0001f);
}

GP_TEST(subtitle_time_falls_back_to_the_text_length) {
    GP_CHECK(std::fabs(gp::subtitle_seconds(3.5f, 40) - 3.5f) < 0.001f);
    GP_CHECK(gp::subtitle_seconds(0.0f, 5) == 1.0f);
    GP_CHECK(std::fabs(gp::subtitle_seconds(0.0f, 40) - 4.0f) < 0.001f);
    GP_CHECK(gp::subtitle_seconds(0.0f, 100) > gp::subtitle_seconds(0.0f, 20));
    GP_CHECK(gp::subtitle_seconds(0.0f, 10000) == 8.0f);
}

GP_TEST(music_theme_names_come_from_the_zone_name) {
    GP_CHECK(gp::music_theme_prefix("KLOSTEROUT_MOO") == "MOO");
    GP_CHECK(gp::music_theme_prefix("MUSICZONE_DEF") == "DEF");
    GP_CHECK(gp::music_theme_prefix("NEWCAMP_NCO") == "NCO");
    GP_CHECK(gp::music_theme_prefix("XAR") == "XAR");
    GP_CHECK(gp::music_theme_name("KHO", false, gp::MusicSituation::Standard) == "KHO_DAY_STD");
    GP_CHECK(gp::music_theme_name("kho", true, gp::MusicSituation::Fight) == "KHO_NGT_FGT");
    GP_CHECK(gp::music_theme_name("DEF", false, gp::MusicSituation::Threat) == "DEF_DAY_THR");
}

GP_TEST(music_night_runs_from_the_evening_to_the_morning) {
    GP_CHECK(!gp::music_is_night(12.0f));
    GP_CHECK(!gp::music_is_night(6.5f));
    GP_CHECK(!gp::music_is_night(18.5f));
    GP_CHECK(gp::music_is_night(18.6f));
    GP_CHECK(gp::music_is_night(20.0f));
    GP_CHECK(gp::music_is_night(2.0f));
    GP_CHECK(gp::music_is_night(6.4f));
    GP_CHECK(gp::music_is_night(26.0f));
    GP_CHECK(!gp::music_is_night(36.0f));
}

GP_TEST(music_zone_picks_the_highest_priority_at_the_point) {
    std::vector<gp::MusicZone> zones;
    zones.push_back(make_zone("VALLEY_TAL", 0, 1000, 1));
    zones.push_back(make_zone("TOWER_XAR", 400, 600, 3));
    gp::MusicZone fallback = make_zone("MUSICZONE_DEF", -1, -1, 0);
    fallback.fallback = true;
    zones.push_back(fallback);

    const gp::MusicZone* outside = gp::music_zone_at(zones, gp::Vec3{5000, 0, 0});
    GP_REQUIRE(outside != nullptr);
    GP_CHECK(outside->prefix == "DEF");
    const gp::MusicZone* valley = gp::music_zone_at(zones, gp::Vec3{100, 0, 0});
    GP_REQUIRE(valley != nullptr);
    GP_CHECK(valley->prefix == "TAL");
    const gp::MusicZone* tower = gp::music_zone_at(zones, gp::Vec3{500, 0, 0});
    GP_REQUIRE(tower != nullptr);
    GP_CHECK(tower->prefix == "XAR");

    zones[1].enabled = false;
    const gp::MusicZone* disabled = gp::music_zone_at(zones, gp::Vec3{500, 0, 0});
    GP_REQUIRE(disabled != nullptr);
    GP_CHECK(disabled->prefix == "TAL");
}

GP_TEST(music_values_resolve_against_the_chord_and_the_scale) {
    const gp::DmChord chord = gothic_chord();
    const uint8_t mode = 14;
    GP_CHECK(gp::music_value_note(0x1000, mode, chord) == 12);
    GP_CHECK(gp::music_value_note(0x4100, mode, chord) == 52);
    GP_CHECK(gp::music_value_note(0x4200, mode, chord) == 55);
    GP_CHECK(gp::music_value_note(0x1210, mode, chord) == 21);
    GP_CHECK(gp::music_value_note(0x100F, mode, chord) == 11);
    GP_CHECK(gp::music_value_note(0x1001, mode, chord) == 13);
    GP_CHECK(gp::music_value_note(0xA000, mode, chord) == 120);
    GP_CHECK(gp::music_value_note(30, 0, chord) == 30);
    GP_CHECK(gp::music_value_note(0x1210, 16, chord) == 16);
}

GP_TEST(music_time_signature_converts_grids_and_measures) {
    gp::DmTimeSignature four;
    GP_CHECK(four.ticks_per_beat() == 768);
    GP_CHECK(four.ticks_per_grid() == 384);
    GP_CHECK(four.ticks_per_measure() == 3072);
    gp::DmTimeSignature eighths{4, 8, 4};
    GP_CHECK(eighths.ticks_per_beat() == 384);
    GP_CHECK(eighths.ticks_per_grid() == 96);
    GP_CHECK(eighths.ticks_per_measure() == 1536);
}

GP_TEST(dls_regions_are_chosen_by_key_and_velocity) {
    gp::DlsInstrument instrument;
    gp::DlsRegion low;
    low.key_low = 0;
    low.key_high = 59;
    low.wave = 1;
    gp::DlsRegion high;
    high.key_low = 60;
    high.key_high = 127;
    high.wave = 2;
    high.velocity_low = 64;
    instrument.regions.push_back(low);
    instrument.regions.push_back(high);
    GP_REQUIRE(instrument.region_for(40, 100) != nullptr);
    GP_CHECK(instrument.region_for(40, 100)->wave == 1);
    GP_REQUIRE(instrument.region_for(72, 100) != nullptr);
    GP_CHECK(instrument.region_for(72, 100)->wave == 2);
    GP_REQUIRE(instrument.region_for(72, 10) != nullptr);
    GP_CHECK(instrument.region_for(72, 10)->wave == 2);
    GP_CHECK(instrument.region_for(200, 100) == nullptr);
    GP_CHECK(gp::dls_time_cents(0) > 0.99f && gp::dls_time_cents(0) < 1.01f);
    GP_CHECK(gp::dls_time_cents(-0x7FFFFFFF) == 0.0f);
    GP_CHECK(gp::dls_time_cents(1200 * 65536) > 1.99f);
}

GP_TEST(music_player_follows_the_zone_and_the_situation) {
    auto themes = std::make_shared<gp::MusicThemes>();
    for (const char* name : {"KHO_DAY_STD", "KHO_DAY_FGT", "DEF_DAY_STD", "DEF_NGT_STD"}) {
        gp::MusicTheme theme;
        theme.name = name;
        theme.file = std::string(name) + ".sgt";
        themes->add(theme);
    }
    gp::MusicPlayer player;
    player.set_themes(themes);
    player.set_directory(std::make_shared<gp::MusicDirectory>());
    std::vector<gp::MusicZone> zones;
    zones.push_back(make_zone("KHORINIS_KHO", 0, 1000, 1));
    player.set_zones(zones);

    player.set_listener(gp::Vec3{500, 0, 0});
    player.update(0.1f);
    GP_CHECK(player.wanted() == "KHO_DAY_STD");
    gp::MusicTheme pending;
    GP_REQUIRE(player.take_pending(pending));
    GP_CHECK(pending.name == "KHO_DAY_STD");
    GP_CHECK(!player.take_pending(pending));

    player.set_situation(gp::MusicSituation::Fight);
    player.update(0.1f);
    GP_CHECK(player.wanted() == "KHO_DAY_FGT");

    player.set_situation(gp::MusicSituation::Threat);
    player.update(0.1f);
    GP_CHECK(player.wanted() == "KHO_DAY_FGT");

    player.set_listener(gp::Vec3{5000, 0, 0});
    player.set_situation(gp::MusicSituation::Standard);
    player.update(0.1f);
    GP_CHECK(player.wanted().empty() || player.wanted() == "DEF_DAY_STD");

    player.request("DEF_NGT_STD");
    player.update(0.1f);
    GP_CHECK(player.wanted() == "DEF_NGT_STD");

    std::vector<float> buffer(256 * 2, 1.0f);
    player.render(buffer.data(), 256);
    GP_CHECK(peak_of(buffer) == 0.0f);
}

GP_TEST(integration_gothic2_music_themes) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::MusicThemes themes;
    std::string error;
    GP_REQUIRE(themes.load(dir, &error));
    GP_CHECK(themes.size() > 60);
    GP_CHECK(themes.settings().sample_rate == 44100);
    GP_CHECK(themes.settings().channels == 32);
    GP_CHECK(themes.settings().reverb);

    const gp::MusicTheme* menu = themes.find("SYS_MENU");
    GP_REQUIRE(menu != nullptr);
    GP_CHECK(menu->file == "gamestart.sgt");
    GP_CHECK(menu->transition == gp::MusicTransition::None);
    GP_CHECK(menu->transition_time == gp::MusicTransitionTime::Beat);
    GP_CHECK(std::fabs(menu->reverb_time - 8500.0f) < 1.0f);

    const gp::MusicTheme* standard = themes.find("kho_day_std");
    GP_REQUIRE(standard != nullptr);
    GP_CHECK(standard->file == "kh_daystd.sgt");
    GP_CHECK(standard->loop);
    GP_CHECK(standard->transition == gp::MusicTransition::Break);
    GP_CHECK(standard->transition_time == gp::MusicTransitionTime::Measure);
    GP_CHECK(std::fabs(standard->reverb_mix + 8.0f) < 0.01f);

    gp::MusicDirectory directory;
    GP_REQUIRE(directory.scan(dir, &error));
    GP_CHECK(directory.size() > 90);
    size_t missing = 0;
    for (const gp::MusicTheme& theme : themes.entries()) {
        if (directory.resolve(theme.file).empty()) ++missing;
    }
    GP_CHECK(missing == 0);
    GP_CHECK(!directory.resolve("NW_DAYSTD.SGT").empty());
}

GP_TEST(integration_gothic2_segment_and_style) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::MusicDirectory directory;
    std::string error;
    GP_REQUIRE(directory.scan(dir, &error));
    const std::string path = directory.resolve("nw_daystd.sgt");
    GP_REQUIRE(!path.empty());
    auto file = gp::MappedFile::open(path, &error);
    GP_REQUIRE(file != nullptr);
    gp::DmSegment segment;
    GP_REQUIRE(gp::load_dm_segment(file->bytes(), segment, &error));
    GP_CHECK(segment.name == "NW_DayStd");
    GP_CHECK(segment.style_file == "NewWorld.sty");
    GP_CHECK(segment.repeats == 9999);
    GP_CHECK(segment.length == 264192);
    GP_REQUIRE(segment.chords.size() == 1);
    GP_CHECK(segment.chords[0].chord_pattern == 0x00000091u);
    GP_CHECK(segment.chords[0].scale_pattern == 0x00AB5AB5u);
    GP_CHECK(segment.chords[0].chord_root == 12);
    GP_CHECK(segment.commands.size() == 5);
    GP_CHECK(segment.commands[0].groove == 1);
    GP_CHECK(segment.commands[4].groove == 5);
    GP_CHECK(gp::groove_at(segment, 0) == 1);
    GP_CHECK(gp::groove_at(segment, 100000) == 2);
    GP_REQUIRE(segment.band.size() == 21);
    GP_CHECK(segment.band[0].collection == "DLS_Bass.dls");
    GP_CHECK(segment.band[0].patch == 0x00000101u);
    GP_CHECK(segment.band[0].volume == 71);
    GP_CHECK(segment.band[1].pan == 127);
    GP_CHECK(std::fabs(segment.tempo - 90.0) < 0.01);

    const std::string style_path = directory.resolve(segment.style_file);
    GP_REQUIRE(!style_path.empty());
    auto style_file = gp::MappedFile::open(style_path, &error);
    GP_REQUIRE(style_file != nullptr);
    gp::DmStyle style;
    GP_REQUIRE(gp::load_dm_style(style_file->bytes(), style, &error));
    GP_CHECK(style.name == "NewWorld");
    GP_CHECK(std::fabs(style.tempo - 90.0) < 0.01);
    GP_CHECK(style.time_signature.beats_per_measure == 4);
    GP_CHECK(style.time_signature.grids_per_beat == 2);
    GP_CHECK(style.parts.size() == 139);
    GP_CHECK(style.patterns.size() == 8);
    size_t notes = 0;
    for (const gp::DmPart& part : style.parts) notes += part.notes.size();
    GP_CHECK(notes == 1337);
    uint32_t random = 7;
    const gp::DmPattern* pattern = gp::pick_dm_pattern(style, 1, 0, random);
    GP_REQUIRE(pattern != nullptr);
    GP_CHECK(pattern->name == "NW_DayStd_90_01");
    GP_CHECK(pattern->measures == 20);
    GP_CHECK(!pattern->refs.empty());
    GP_CHECK(pattern->refs[0].pchannel < 32);
}

GP_TEST(integration_gothic2_dls_collection) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::MusicDirectory directory;
    std::string error;
    GP_REQUIRE(directory.scan(dir, &error));
    const std::string path = directory.resolve("DLS_Metronom.dls");
    GP_REQUIRE(!path.empty());
    auto file = gp::MappedFile::open(path, &error);
    GP_REQUIRE(file != nullptr);
    gp::DlsCollection collection;
    GP_REQUIRE(collection.load(file->bytes(), &error));
    GP_CHECK(collection.name() == "DLS_Metronom");
    GP_REQUIRE(collection.instruments().size() == 1);
    const gp::DlsInstrument& instrument = collection.instruments()[0];
    GP_CHECK(instrument.drums);
    GP_CHECK(instrument.program == 10);
    GP_CHECK(instrument.regions.size() == 2);
    GP_CHECK(instrument.envelope.release > 0.01f);
    GP_REQUIRE(collection.wave_count() == 2);
    const gp::DlsWave* wave = collection.wave(instrument.regions[0].wave);
    GP_REQUIRE(wave != nullptr);
    GP_CHECK(wave->sample_rate == 44100);
    GP_CHECK(wave->samples.size() > 10000);
    GP_CHECK(collection.sample_bytes() > 20000);
    const gp::DlsInstrument* found = collection.find(0x8000010Au);
    GP_CHECK(found == &instrument);

    const std::string flute = directory.resolve("DLS_Flute.dls");
    GP_REQUIRE(!flute.empty());
    auto flute_file = gp::MappedFile::open(flute, &error);
    GP_REQUIRE(flute_file != nullptr);
    gp::DlsCollection flutes;
    GP_REQUIRE(flutes.load(flute_file->bytes(), &error));
    GP_CHECK(flutes.instruments().size() == 2);
    GP_CHECK(flutes.instruments()[0].regions.size() == 25);
    const gp::DlsInstrument* left = flutes.find(0x00000103u);
    GP_REQUIRE(left != nullptr);
    GP_CHECK(left->name == "Flute_L");
    size_t loops = 0;
    for (const gp::DlsRegion& region : left->regions) {
        const gp::DlsWave* sample = flutes.wave(region.wave);
        GP_REQUIRE(sample != nullptr);
        if ((region.own_sampler ? region.sampler : sample->sampler).loop) ++loops;
    }
    GP_CHECK(loops > 0);
}

GP_TEST(integration_gothic2_music_zones) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    std::string error;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world, &error));
    const std::vector<gp::MusicZone> zones = gp::collect_music_zones(world.vobs);
    GP_CHECK(zones.size() == 37);
    size_t with_priority = 0;
    for (const gp::MusicZone& zone : zones) {
        GP_CHECK(!zone.prefix.empty());
        if (zone.priority > 1) ++with_priority;
    }
    GP_CHECK(with_priority > 0);
    const gp::MusicZone* market = gp::music_zone_at(zones, gp::Vec3{9977, 420, 3035});
    GP_REQUIRE(market != nullptr);
    GP_CHECK(market->prefix == "KHO");
    const gp::MusicZone* tower = gp::music_zone_at(zones, gp::Vec3{30928, 5000, -14543});
    GP_REQUIRE(tower != nullptr);
    GP_CHECK(tower->prefix == "XAR");
}

GP_TEST(integration_gothic2_renders_a_theme) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::MusicDirectory directory;
    std::string error;
    GP_REQUIRE(directory.scan(dir, &error));
    gp::MusicThemes themes;
    GP_REQUIRE(themes.load(dir, &error));
    const gp::MusicTheme* theme = themes.find("KHO_DAY_STD");
    GP_REQUIRE(theme != nullptr);

    gp::DlsCache cache;
    gp::MusicPerformance performance;
    GP_REQUIRE(performance.load(directory, cache, *theme, 44100, &error));
    const gp::MusicStats loaded = performance.stats();
    GP_CHECK(loaded.notes > 200);
    GP_CHECK(loaded.instruments > 10);
    GP_CHECK(loaded.low_note > 0);
    GP_CHECK(loaded.high_note < 120);
    GP_CHECK(loaded.length > 60.0f);
    GP_CHECK(cache.bytes() > 1000000);

    std::vector<float> buffer(44100 * 2 * 4, 0.0f);
    for (size_t done = 0; done < 44100u * 4u; done += 1024) {
        performance.render(buffer.data() + done * 2, 1024, 1.0f);
    }
    GP_CHECK(peak_of(buffer) > 0.01f);
    GP_CHECK(peak_of(buffer) <= 1.0f);
    GP_CHECK(rms_of(buffer) > 0.001);
    GP_CHECK(performance.position() > 3.9f);
    GP_CHECK(performance.seconds_to_boundary(gp::MusicTransitionTime::Immediate) == 0.0f);
    GP_CHECK(performance.seconds_to_boundary(gp::MusicTransitionTime::Measure) > 0.0f);
    GP_CHECK(performance.seconds_to_boundary(gp::MusicTransitionTime::Measure) < 10.0f);
    GP_CHECK(performance.seconds_to_boundary(gp::MusicTransitionTime::Beat) <=
             performance.seconds_to_boundary(gp::MusicTransitionTime::Measure) + 0.001f);
    performance.release();
    for (int i = 0; i < 2000 && !performance.finished(); ++i) {
        performance.render(buffer.data(), 1024, 1.0f);
    }
    GP_CHECK(performance.finished());
}

GP_TEST(integration_gothic2_music_player_plays_and_switches) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    std::string error;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world, &error));
    auto themes = std::make_shared<gp::MusicThemes>();
    GP_REQUIRE(themes->load(dir, &error));
    auto directory = std::make_shared<gp::MusicDirectory>();
    GP_REQUIRE(directory->scan(dir, &error));

    gp::MusicPlayer player;
    player.set_themes(themes);
    player.set_directory(directory);
    player.set_zones(gp::collect_music_zones(world.vobs));
    player.set_listener(gp::Vec3{9977, 420, 3035});
    player.set_hours(12.0f);

    const auto pump = [&](const char* expected) {
        player.update(1.0f / 60.0f);
        GP_CHECK(player.wanted() == expected);
        gp::MusicTheme theme;
        if (!player.take_pending(theme)) return;
        auto performance = std::make_unique<gp::MusicPerformance>();
        std::string load_error;
        if (!performance->load(*directory, player.cache(), theme, player.sample_rate(), &load_error)) {
            std::fprintf(stderr, "music load failed: %s\n", load_error.c_str());
            ++gptest::failures();
            return;
        }
        player.submit(std::move(performance));
    };

    pump("KHO_DAY_STD");
    GP_CHECK(player.playing() == "KHO_DAY_STD");
    std::vector<float> buffer(1024 * 2, 0.0f);
    float peak = 0;
    for (int i = 0; i < 120; ++i) {
        player.render(buffer.data(), 1024);
        peak = std::max(peak, peak_of(buffer));
    }
    GP_CHECK(peak > 0.001f);
    GP_CHECK(peak <= 1.0f);

    player.set_situation(gp::MusicSituation::Fight);
    pump("KHO_DAY_FGT");
    GP_CHECK(player.playing() == "KHO_DAY_FGT");
    peak = 0;
    for (int i = 0; i < 400; ++i) {
        player.render(buffer.data(), 1024);
        peak = std::max(peak, peak_of(buffer));
    }
    GP_CHECK(peak > 0.001f);
    GP_CHECK(peak <= 1.0f);
    const gp::MusicStats stats = player.stats();
    GP_CHECK(stats.notes > 100);
    GP_CHECK(stats.collections > 1);

    player.set_enabled(false);
    std::fill(buffer.begin(), buffer.end(), 1.0f);
    player.render(buffer.data(), 1024);
    GP_CHECK(peak_of(buffer) == 0.0f);
}

GP_TEST(integration_gothic2_speech_clips) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    size_t checked = 0;
    size_t mismatched = 0;
    for (const auto& archive : vfs.archives()) {
        for (const gp::VdfEntry& entry : archive->entries()) {
            if (entry.name.size() < 8 || entry.name.compare(0, 4, "DIA_") != 0) continue;
            if (entry.name.compare(entry.name.size() - 4, 4, ".WAV") != 0) continue;
            const auto data = vfs.read(entry.name);
            if (data.empty()) continue;
            float seconds = 0;
            if (!gp::wav_duration(data, seconds, nullptr)) continue;
            gp::AudioClip clip;
            if (!gp::decode_wav(data, clip, nullptr)) continue;
            if (std::fabs(seconds - clip.duration()) > 0.05f) ++mismatched;
            GP_CHECK(seconds > 0.05f);
            if (++checked >= 20) break;
        }
        if (checked >= 20) break;
    }
    GP_CHECK(checked >= 10);
    GP_CHECK(mismatched == 0);
}

GP_TEST(integration_gothic1_music_themes) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic I installation");
    gp::MusicThemes themes;
    std::string error;
    GP_REQUIRE(themes.load(dir, &error));
    GP_CHECK(themes.size() > 100);
    GP_CHECK(themes.settings().channels == 16);
    const gp::MusicTheme* camp = themes.find("OC_DAY_STD");
    GP_REQUIRE(camp != nullptr);
    GP_CHECK(camp->file == "oc_day_std.sgt");

    gp::MusicDirectory directory;
    GP_REQUIRE(directory.scan(dir, &error));
    GP_CHECK(directory.size() > 30);
    gp::DlsCache cache;
    gp::MusicPerformance performance;
    GP_REQUIRE(performance.load(directory, cache, *camp, 44100, &error));
    GP_CHECK(performance.stats().notes > 100);
    std::vector<float> buffer(2048 * 2, 0.0f);
    for (int i = 0; i < 40; ++i) performance.render(buffer.data(), 2048, 1.0f);
    GP_CHECK(peak_of(buffer) > 0.001f);
}
