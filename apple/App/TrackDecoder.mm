#import "TrackDecoder.h"
#import <AudioToolbox/AudioToolbox.h>

#include <algorithm>
#include <cstring>
#include <span>

namespace {

class AppleTrackDecoder final : public gp::TrackDecoder {
public:
    AppleTrackDecoder(std::shared_ptr<const gp::Vfs> vfs, std::span<const std::byte> bytes)
        : vfs_(std::move(vfs)), bytes_(bytes) {}

    ~AppleTrackDecoder() override {
        if (ext_) ExtAudioFileDispose(ext_);
        if (file_) AudioFileClose(file_);
    }

    bool open(uint32_t rate, std::string* error) {
        OSStatus status = AudioFileOpenWithCallbacks(this, &AppleTrackDecoder::read_proc, nullptr,
                                                     &AppleTrackDecoder::size_proc, nullptr, 0, &file_);
        if (status != noErr) return fail("AudioFileOpenWithCallbacks", status, error);
        status = ExtAudioFileWrapAudioFileID(file_, false, &ext_);
        if (status != noErr) return fail("ExtAudioFileWrapAudioFileID", status, error);
        AudioStreamBasicDescription source{};
        UInt32 size = sizeof(source);
        status = ExtAudioFileGetProperty(ext_, kExtAudioFileProperty_FileDataFormat, &size, &source);
        if (status != noErr) return fail("file format", status, error);
        SInt64 length = 0;
        size = sizeof(length);
        status = ExtAudioFileGetProperty(ext_, kExtAudioFileProperty_FileLengthFrames, &size, &length);
        if (status != noErr) return fail("file length", status, error);
        AudioStreamBasicDescription client{};
        client.mSampleRate = double(rate);
        client.mFormatID = kAudioFormatLinearPCM;
        client.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        client.mChannelsPerFrame = 2;
        client.mBitsPerChannel = 32;
        client.mBytesPerFrame = 8;
        client.mFramesPerPacket = 1;
        client.mBytesPerPacket = 8;
        status = ExtAudioFileSetProperty(ext_, kExtAudioFileProperty_ClientDataFormat, sizeof(client), &client);
        if (status != noErr) return fail("client format", status, error);
        const double source_rate = source.mSampleRate > 0 ? source.mSampleRate : double(rate);
        frames_ = uint64_t(std::max<SInt64>(0, length) * double(rate) / source_rate);
        return true;
    }

    uint64_t frames() const override { return frames_; }

    size_t read(float* stereo, size_t frames) override {
        AudioBufferList list{};
        list.mNumberBuffers = 1;
        list.mBuffers[0].mNumberChannels = 2;
        list.mBuffers[0].mDataByteSize = UInt32(frames * 8);
        list.mBuffers[0].mData = stereo;
        UInt32 count = UInt32(frames);
        if (ExtAudioFileRead(ext_, &count, &list) != noErr) return 0;
        return size_t(count);
    }

    bool rewind() override { return ExtAudioFileSeek(ext_, 0) == noErr; }

private:
    static OSStatus read_proc(void* client, SInt64 position, UInt32 request, void* buffer, UInt32* actual) {
        auto* self = static_cast<AppleTrackDecoder*>(client);
        const SInt64 size = SInt64(self->bytes_.size());
        if (position < 0 || position > size) {
            *actual = 0;
            return kAudioFilePositionError;
        }
        const UInt32 count = UInt32(std::min<SInt64>(request, size - position));
        std::memcpy(buffer, self->bytes_.data() + position, count);
        *actual = count;
        return noErr;
    }

    static SInt64 size_proc(void* client) { return SInt64(static_cast<AppleTrackDecoder*>(client)->bytes_.size()); }

    static bool fail(const char* what, OSStatus status, std::string* error) {
        if (error) *error = std::string(what) + " failed (" + std::to_string(int(status)) + ")";
        return false;
    }

    std::shared_ptr<const gp::Vfs> vfs_;
    std::span<const std::byte> bytes_;
    AudioFileID file_ = nullptr;
    ExtAudioFileRef ext_ = nullptr;
    uint64_t frames_ = 0;
};

}

gp::TrackOpener gp_track_opener(std::shared_ptr<const gp::Vfs> vfs) {
    return [vfs](const std::string& file, uint32_t rate, std::string* error) -> std::unique_ptr<gp::TrackDecoder> {
        if (!vfs) {
            if (error) *error = "no game files";
            return nullptr;
        }
        const std::span<const std::byte> bytes = vfs->read(file);
        if (bytes.empty()) {
            if (error) *error = "not found";
            return nullptr;
        }
        auto decoder = std::make_unique<AppleTrackDecoder>(vfs, bytes);
        if (!decoder->open(rate, error)) return nullptr;
        return decoder;
    };
}
