#include "test.h"

#include "gp/audio.h"
#include "gp/sound_mixer.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace {

void put(std::vector<std::byte>& out, const void* data, size_t size) {
    const auto* bytes = static_cast<const std::byte*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

void put_u32(std::vector<std::byte>& out, uint32_t value) { put(out, &value, 4); }
void put_u16(std::vector<std::byte>& out, uint16_t value) { put(out, &value, 2); }

std::vector<std::byte> pcm16_wav(uint32_t rate, uint16_t channels, const std::vector<int16_t>& samples) {
    std::vector<std::byte> out;
    const uint32_t bytes = uint32_t(samples.size() * 2);
    put(out, "RIFF", 4);
    put_u32(out, 36 + bytes);
    put(out, "WAVEfmt ", 8);
    put_u32(out, 16);
    put_u16(out, 1);
    put_u16(out, channels);
    put_u32(out, rate);
    put_u32(out, rate * channels * 2);
    put_u16(out, uint16_t(channels * 2));
    put_u16(out, 16);
    put(out, "data", 4);
    put_u32(out, bytes);
    put(out, samples.data(), bytes);
    return out;
}

std::shared_ptr<const gp::PcmClip> constant_clip(uint32_t rate, size_t frames, int16_t value, uint16_t channels = 1) {
    auto clip = std::make_shared<gp::PcmClip>();
    const std::vector<int16_t> samples(frames * channels, value);
    const gp::ClipLoad result = gp::load_pcm_clip(pcm16_wav(rate, channels, samples), 1u << 30, *clip);
    return result == gp::ClipLoad::Loaded ? clip : nullptr;
}

float peak(const std::vector<float>& buffer, size_t channel) {
    float value = 0;
    for (size_t i = channel; i < buffer.size(); i += 2) value = std::max(value, std::fabs(buffer[i]));
    return value;
}

}

GP_TEST(sample_buffer_allocates_without_throwing) {
    gp::SampleBuffer buffer;
    GP_CHECK(buffer.allocate(0));
    GP_CHECK(buffer.empty());
    GP_REQUIRE(buffer.allocate(100));
    GP_CHECK(buffer.size() == 100);
    GP_CHECK(buffer.bytes() == 200);
    buffer.truncate(40);
    GP_CHECK(buffer.size() == 40);
    buffer.truncate(400);
    GP_CHECK(buffer.size() == 40);
    GP_CHECK(!buffer.allocate(size_t(1) << 50));
    GP_CHECK(buffer.empty());
}

GP_TEST(pcm_clip_load_checks_the_size_before_allocating) {
    std::vector<int16_t> samples(1000);
    for (size_t i = 0; i < samples.size(); ++i) samples[i] = int16_t(i);
    const std::vector<std::byte> wav = pcm16_wav(22050, 1, samples);

    gp::PcmClip clip;
    std::string error;
    GP_CHECK(gp::load_pcm_clip(wav, 100, clip, &error) == gp::ClipLoad::TooLarge);
    GP_CHECK(clip.samples.empty());
    GP_REQUIRE(gp::load_pcm_clip(wav, 2000, clip, &error) == gp::ClipLoad::Loaded);
    GP_CHECK(clip.frames() == 1000);
    GP_CHECK(clip.bytes() == 2000);
    GP_CHECK(clip.sample_rate == 22050);
    GP_CHECK(clip.samples[999] == 999);
    GP_CHECK(std::fabs(clip.duration() - 1000.0f / 22050.0f) < 1e-6f);

    const std::vector<std::byte> junk(64, std::byte{7});
    GP_CHECK(gp::load_pcm_clip(junk, 1u << 20, clip, &error) == gp::ClipLoad::Invalid);

    gp::WaveFormat format;
    size_t frames = 0;
    GP_REQUIRE(gp::wav_info(wav, format, frames));
    GP_CHECK(frames == 1000);
    GP_CHECK(format.channels == 1);
}

GP_TEST(decode_wave_into_stops_at_the_capacity) {
    gp::WaveFormat format;
    format.format = 1;
    format.channels = 1;
    format.sample_rate = 22050;
    format.bits = 16;
    std::vector<int16_t> samples(100, 1234);
    std::vector<std::byte> data(samples.size() * 2);
    std::memcpy(data.data(), samples.data(), data.size());
    int16_t out[10] = {};
    size_t written = 0;
    GP_REQUIRE(gp::decode_wave_into(format, data, out, 10, written));
    GP_CHECK(written == 10);
    GP_CHECK(out[9] == 1234);
    format.channels = 2;
    GP_REQUIRE(gp::decode_wave_into(format, data, out, 9, written));
    GP_CHECK(written == 8);
}

GP_TEST(sound_mixer_plays_a_one_shot_and_reports_it) {
    gp::SoundMixer mixer;
    mixer.set_sample_rate(44100);
    const auto clip = constant_clip(44100, 100, 16384);
    GP_REQUIRE(clip != nullptr);
    GP_REQUIRE(mixer.start(7, clip, false, 1.0f, 0.0f));
    GP_CHECK(mixer.playing(7));
    std::vector<float> buffer(64 * 2);
    mixer.render(buffer.data(), 64);
    GP_CHECK(peak(buffer, 0) > 0.3f);
    GP_CHECK(std::fabs(peak(buffer, 0) - peak(buffer, 1)) < 0.001f);
    std::vector<uint32_t> finished;
    mixer.collect_finished(finished);
    GP_CHECK(finished.empty());
    mixer.render(buffer.data(), 64);
    mixer.collect_finished(finished);
    GP_REQUIRE(finished.size() == 1);
    GP_CHECK(finished[0] == 7);
    GP_CHECK(mixer.voices() == 0);
    GP_CHECK(!mixer.playing(7));
}

GP_TEST(sound_mixer_loops_until_stopped) {
    gp::SoundMixer mixer;
    mixer.set_sample_rate(44100);
    const auto clip = constant_clip(44100, 50, 8000);
    GP_REQUIRE(clip != nullptr);
    GP_REQUIRE(mixer.start(3, clip, true, 0.5f, 0.0f));
    std::vector<float> buffer(512 * 2);
    for (int i = 0; i < 10; ++i) mixer.render(buffer.data(), 512);
    GP_CHECK(peak(buffer, 0) > 0.05f);
    std::vector<uint32_t> finished;
    mixer.collect_finished(finished);
    GP_CHECK(finished.empty());
    GP_CHECK(mixer.voices() == 1);
    mixer.stop(3);
    GP_CHECK(!mixer.playing(3));
    mixer.render(buffer.data(), 512);
    mixer.collect_finished(finished);
    GP_CHECK(finished.empty());
    GP_CHECK(mixer.voices() == 0);
}

GP_TEST(sound_mixer_pans_and_resamples) {
    gp::SoundMixer mixer;
    mixer.set_sample_rate(44100);
    const auto clip = constant_clip(22050, 100, 16384);
    GP_REQUIRE(clip != nullptr);
    GP_REQUIRE(mixer.start(1, clip, false, 1.0f, -1.0f));
    std::vector<float> buffer(150 * 2);
    mixer.render(buffer.data(), 150);
    GP_CHECK(peak(buffer, 0) > 0.4f);
    GP_CHECK(peak(buffer, 1) < 0.01f);
    std::vector<uint32_t> finished;
    mixer.collect_finished(finished);
    GP_CHECK(finished.empty());
    mixer.render(buffer.data(), 150);
    mixer.collect_finished(finished);
    GP_CHECK(finished.size() == 1);

    const auto stereo = constant_clip(44100, 100, 16384, 2);
    GP_REQUIRE(stereo != nullptr);
    GP_REQUIRE(mixer.start(2, stereo, false, 1.0f, 1.0f));
    mixer.render(buffer.data(), 50);
    GP_CHECK(peak(buffer, 0) < 0.01f);
    GP_CHECK(peak(buffer, 1) > 0.4f);
}

GP_TEST(sound_mixer_has_a_fixed_number_of_voices) {
    gp::SoundMixer mixer;
    const auto clip = constant_clip(44100, 100, 1000);
    GP_REQUIRE(clip != nullptr);
    for (uint32_t voice = 1; voice <= gp::SoundMixer::kMaxVoices; ++voice) {
        GP_CHECK(mixer.start(voice, clip, true, 0.1f, 0.0f));
    }
    GP_CHECK(!mixer.start(1000, clip, true, 0.1f, 0.0f));
    GP_CHECK(mixer.start(1, clip, true, 0.1f, 0.0f));
    GP_CHECK(!mixer.start(2000, nullptr, false, 1.0f, 0.0f));
    std::vector<float> buffer(256 * 2);
    mixer.render(buffer.data(), 256);
    GP_CHECK(peak(buffer, 0) <= 1.0f);
    mixer.stop_all();
    mixer.render(buffer.data(), 256);
    GP_CHECK(mixer.voices() == 0);
}

GP_TEST(integration_gothic2_clips_fit_the_budget) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    for (const char* name : {"GAMESTART.WAV", "DIA_XARDAS_HELLO_14_00.WAV", "TORCH_BURN.WAV", "CHAPTER_01.WAV"}) {
        const auto data = vfs.read(name);
        if (data.empty()) continue;
        gp::WaveFormat format;
        size_t frames = 0;
        GP_REQUIRE(gp::wav_info(data, format, frames));
        gp::PcmClip clip;
        GP_REQUIRE(gp::load_pcm_clip(data, 16u << 20, clip) == gp::ClipLoad::Loaded);
        GP_CHECK(clip.frames() <= frames);
        GP_CHECK(clip.frames() + 2 >= frames);
        gp::AudioClip reference;
        GP_REQUIRE(gp::decode_wav(data, reference));
        GP_CHECK(reference.samples.size() == clip.samples.size());
        GP_CHECK(std::memcmp(reference.samples.data(), clip.samples.data(), clip.bytes()) == 0);
    }
    gp::PcmClip big;
    GP_CHECK(gp::load_pcm_clip(vfs.read("GAMESTART.WAV"), 1u << 20, big) == gp::ClipLoad::TooLarge);
}
