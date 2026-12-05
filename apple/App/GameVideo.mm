#import "GameVideo.h"

#import "Audio.h"
#import "GameVideoPrepare.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <UIKit/UIKit.h>

#include "gp/bink.h"
#include "gp/mapped_file.h"
#include "gp/texture.h"

#include <atomic>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kVideoBitRate = 3000000;
constexpr int kAudioBitRate = 128000;

std::atomic<bool> g_cancel_preparing{false};

NSString* movie_name(NSString* name) {
    NSString* base = name.lastPathComponent.uppercaseString;
    const NSRange dot = [base rangeOfString:@"."];
    if (dot.location != NSNotFound) base = [base substringToIndex:dot.location];
    return [base stringByAppendingString:@".mp4"];
}

constexpr double kWriterStall = 20.0;
constexpr const char* kFailedMarker = ".failed-2";

NSURL* failed_marker(NSURL* movie) {
    return [NSURL fileURLWithPath:[movie.path stringByAppendingString:@(kFailedMarker)]];
}

CVPixelBufferRef pixel_buffer(AVAssetWriterInputPixelBufferAdaptor* adaptor, const gp::BinkPicture& picture) {
    CVPixelBufferRef buffer = nullptr;
    if (!adaptor.pixelBufferPool ||
        CVPixelBufferPoolCreatePixelBuffer(nullptr, adaptor.pixelBufferPool, &buffer) != kCVReturnSuccess) {
        return nullptr;
    }
    CVPixelBufferLockBaseAddress(buffer, 0);
    auto* luma = static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(buffer, 0));
    const size_t luma_stride = CVPixelBufferGetBytesPerRowOfPlane(buffer, 0);
    for (uint32_t row = 0; row < picture.height; ++row) {
        std::memcpy(luma + row * luma_stride, picture.y.data() + size_t(row) * picture.width, picture.width);
    }
    auto* chroma = static_cast<uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(buffer, 1));
    const size_t chroma_stride = CVPixelBufferGetBytesPerRowOfPlane(buffer, 1);
    const uint32_t chroma_width = (picture.width + 1) / 2;
    const uint32_t chroma_height = (picture.height + 1) / 2;
    for (uint32_t row = 0; row < chroma_height; ++row) {
        uint8_t* out = chroma + row * chroma_stride;
        const uint8_t* u = picture.u.data() + size_t(row) * chroma_width;
        const uint8_t* v = picture.v.data() + size_t(row) * chroma_width;
        for (uint32_t x = 0; x < chroma_width; ++x) {
            out[x * 2] = u[x];
            out[x * 2 + 1] = v[x];
        }
    }
    CVPixelBufferUnlockBaseAddress(buffer, 0);
    return buffer;
}

CMSampleBufferRef audio_buffer(const std::vector<int16_t>& pcm, uint32_t channels, uint32_t rate, int64_t at) {
    if (pcm.empty() || channels == 0) return nullptr;
    AudioStreamBasicDescription format = {};
    format.mSampleRate = rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
    format.mBytesPerPacket = 2 * channels;
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = 2 * channels;
    format.mChannelsPerFrame = channels;
    format.mBitsPerChannel = 16;
    CMAudioFormatDescriptionRef description = nullptr;
    if (CMAudioFormatDescriptionCreate(nullptr, &format, 0, nullptr, 0, nullptr, nullptr, &description) != noErr) {
        return nullptr;
    }
    const size_t bytes = pcm.size() * sizeof(int16_t);
    CMBlockBufferRef block = nullptr;
    if (CMBlockBufferCreateWithMemoryBlock(nullptr, nullptr, bytes, nullptr, nullptr, 0, bytes, 0, &block) != noErr ||
        CMBlockBufferReplaceDataBytes(pcm.data(), block, 0, bytes) != noErr) {
        if (block) CFRelease(block);
        CFRelease(description);
        return nullptr;
    }
    CMSampleBufferRef sample = nullptr;
    const CMItemCount frames = CMItemCount(pcm.size() / channels);
    CMAudioSampleBufferCreateReadyWithPacketDescriptions(nullptr, block, description, frames, CMTimeMake(at, int32_t(rate)),
                                                         nullptr, &sample);
    CFRelease(block);
    CFRelease(description);
    return sample;
}

bool transcode(const std::string& source, NSURL* target, const std::atomic<bool>* cancel, std::string* error) {
    const auto mapped = gp::MappedFile::open(source, error);
    if (!mapped) return false;
    gp::BinkFile bink;
    if (!bink.open(mapped->bytes(), error)) return false;
    const gp::BinkHeader& header = bink.header();
    gp::BinkVideoDecoder video;
    if (!video.configure(header, error)) return false;
    gp::BinkAudioDecoder audio;
    const bool has_audio = !header.audio.empty() && audio.configure(header.audio.front(), error);

    NSURL* temporary = [target URLByAppendingPathExtension:@"part"];
    [NSFileManager.defaultManager removeItemAtURL:temporary error:nil];
    NSError* failure = nil;
    AVAssetWriter* writer = [AVAssetWriter assetWriterWithURL:temporary fileType:AVFileTypeMPEG4 error:&failure];
    if (!writer) {
        if (error) *error = failure.localizedDescription.UTF8String ?: "cannot create the movie writer";
        return false;
    }
    NSDictionary* video_settings = @{
        AVVideoCodecKey : AVVideoCodecTypeH264,
        AVVideoWidthKey : @(header.width),
        AVVideoHeightKey : @(header.height),
        AVVideoCompressionPropertiesKey : @{AVVideoAverageBitRateKey : @(kVideoBitRate)},
    };
    AVAssetWriterInput* video_input = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo
                                                                         outputSettings:video_settings];
    video_input.expectsMediaDataInRealTime = NO;
    NSDictionary* buffer_settings = @{
        (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
        (id)kCVPixelBufferWidthKey : @(header.width),
        (id)kCVPixelBufferHeightKey : @(header.height),
    };
    AVAssetWriterInputPixelBufferAdaptor* adaptor =
        [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:video_input
                                                                         sourcePixelBufferAttributes:buffer_settings];
    [writer addInput:video_input];
    AVAssetWriterInput* audio_input = nil;
    if (has_audio) {
        NSDictionary* audio_settings = @{
            AVFormatIDKey : @(kAudioFormatMPEG4AAC),
            AVSampleRateKey : @(audio.sample_rate()),
            AVNumberOfChannelsKey : @(audio.channels()),
            AVEncoderBitRateKey : @(kAudioBitRate),
        };
        audio_input = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:audio_settings];
        audio_input.expectsMediaDataInRealTime = NO;
        [writer addInput:audio_input];
    }
    if (![writer startWriting]) {
        if (error) *error = writer.error.localizedDescription.UTF8String ?: "cannot start the movie writer";
        return false;
    }
    [writer startSessionAtSourceTime:kCMTimeZero];
    int64_t samples = 0;
    std::vector<int16_t> pcm;
    bool ok = true;
    uint32_t audio_frame = 0;
    bool audio_done = audio_input == nil;
    const auto feed_audio = [&]() {
        while (!audio_done && audio_input.readyForMoreMediaData) {
            if (audio_frame >= bink.frame_count()) {
                [audio_input markAsFinished];
                audio_done = true;
                break;
            }
            gp::BinkFrame packet;
            std::string problem;
            if (!bink.frame(audio_frame++, packet, &problem)) continue;
            if (packet.audio.empty() || packet.audio.front().data.empty()) continue;
            if (!audio.decode(packet.audio.front().data, pcm, &problem)) continue;
            CMSampleBufferRef sample = audio_buffer(pcm, audio.channels(), audio.sample_rate(), samples);
            samples += int64_t(pcm.size() / std::max<uint32_t>(audio.channels(), 1));
            if (!sample) continue;
            const BOOL appended = [audio_input appendSampleBuffer:sample];
            CFRelease(sample);
            if (!appended) return false;
        }
        return true;
    };
    const auto wait_for = [&](AVAssetWriterInput* input) {
        const auto start = std::chrono::steady_clock::now();
        while (!input.readyForMoreMediaData) {
            if (writer.status == AVAssetWriterStatusFailed) return false;
            if (cancel && cancel->load()) {
                if (error) *error = "cancelled";
                return false;
            }
            if (!feed_audio()) return false;
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > kWriterStall) {
                if (error) *error = "the movie writer stalled";
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    };
    uint32_t damaged = 0;
    for (uint32_t i = 0; i < bink.frame_count() && ok; ++i) {
        if (cancel && cancel->load()) {
            if (error) *error = "cancelled";
            ok = false;
            break;
        }
        gp::BinkFrame frame;
        std::string problem;
        if (!bink.frame(i, frame, &problem) || !video.decode(frame.video, &problem)) {
            if (damaged++ == 0) NSLog(@"GothicPort: %s frame %u: %s", source.c_str(), i, problem.c_str());
            if (i == 0) {
                if (error) *error = problem;
                ok = false;
                break;
            }
        }
        if (!feed_audio()) {
            ok = false;
            break;
        }
        CVPixelBufferRef buffer = pixel_buffer(adaptor, video.picture());
        if (!buffer) {
            ok = false;
            break;
        }
        const CMTime at = CMTimeMake(int64_t(i) * header.rate_denominator, int32_t(header.rate_numerator));
        ok = ok && wait_for(video_input) && [adaptor appendPixelBuffer:buffer withPresentationTime:at];
        CVPixelBufferRelease(buffer);
    }
    if (ok) {
        [video_input markAsFinished];
        while (ok && !audio_done) ok = wait_for(audio_input) && feed_audio();
    }
    if (!ok) {
        [writer cancelWriting];
        [NSFileManager.defaultManager removeItemAtURL:temporary error:nil];
        if (error && error->empty()) *error = writer.error.localizedDescription.UTF8String ?: "movie writing failed";
        return false;
    }
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [writer finishWritingWithCompletionHandler:^{
        dispatch_semaphore_signal(done);
    }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    if (writer.status != AVAssetWriterStatusCompleted) {
        if (error) *error = writer.error.localizedDescription.UTF8String ?: "movie writing failed";
        [NSFileManager.defaultManager removeItemAtURL:temporary error:nil];
        return false;
    }
    [NSFileManager.defaultManager removeItemAtURL:target error:nil];
    if (![NSFileManager.defaultManager moveItemAtURL:temporary toURL:target error:&failure]) {
        if (error) *error = failure.localizedDescription.UTF8String ?: "cannot store the movie";
        return false;
    }
    return true;
}

NSURL* movie_cache(NSString* directory) {
    NSURL* home = [[NSURL fileURLWithPath:directory] URLByAppendingPathComponent:@".gothicport" isDirectory:YES];
    NSURL* old = [home URLByAppendingPathComponent:@"Video" isDirectory:YES];
    if ([NSFileManager.defaultManager fileExistsAtPath:old.path]) [NSFileManager.defaultManager removeItemAtURL:old error:nil];
    return [home URLByAppendingPathComponent:@"Video-2" isDirectory:YES];
}

NSURL* prepared_movie(NSString* directory, NSString* name, BOOL convert, const std::atomic<bool>* cancel) {
    if (directory.length == 0) return nil;
    NSURL* cache = movie_cache(directory);
    [NSFileManager.defaultManager createDirectoryAtURL:cache withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL* movie = [cache URLByAppendingPathComponent:movie_name(name)];
    if ([NSFileManager.defaultManager fileExistsAtPath:movie.path]) return movie;
    if (!convert || [NSFileManager.defaultManager fileExistsAtPath:failed_marker(movie).path]) return nil;
    const std::string source = gp::find_video_file(directory.UTF8String, name.UTF8String);
    if (source.empty()) return nil;
    std::string error;
    if (!transcode(source, movie, cancel, &error)) {
        NSLog(@"GothicPort: video %@ not converted: %s", name, error.c_str());
        if (error != "cancelled") [NSData.data writeToURL:failed_marker(movie) atomically:YES];
        return nil;
    }
    return movie;
}

bool video_failed(NSString* directory, NSString* name) {
    NSURL* cache = movie_cache(directory);
    return [NSFileManager.defaultManager fileExistsAtPath:failed_marker([cache URLByAppendingPathComponent:movie_name(name)]).path];
}

UIWindow* key_window() {
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class]) continue;
        for (UIWindow* window in ((UIWindowScene*)scene).windows) {
            if (window.isKeyWindow) return window;
        }
    }
    return nil;
}

}

@interface GameVideoView : UIView
@end

@implementation GameVideoView

+ (Class)layerClass {
    return AVPlayerLayer.class;
}

@end

@interface GameVideoController : UIViewController
@end

@implementation GameVideoController

- (BOOL)prefersStatusBarHidden {
    return YES;
}

- (BOOL)prefersHomeIndicatorAutoHidden {
    return YES;
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations {
    return UIInterfaceOrientationMaskLandscape;
}

- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures {
    return UIRectEdgeAll;
}

@end

@implementation GameVideo {
    NSString* _directory;
    std::shared_ptr<const gp::Vfs> _vfs;
    dispatch_queue_t _queue;
    AVPlayer* _player;
    UIWindow* _window;
    GameVideoView* _view;
    id _endObserver;
    void (^_completion)(BOOL);
}

+ (GameVideo*)shared {
    static GameVideo* video = [[GameVideo alloc] init];
    return video;
}

- (instancetype)init {
    if ((self = [super init])) {
        _queue = dispatch_queue_create("dev.gothicport.video", DISPATCH_QUEUE_SERIAL);
    }
    return self;
}

- (BOOL)playing {
    return _view != nil;
}

- (void)setGameDirectory:(NSString*)directory vfs:(std::shared_ptr<const gp::Vfs>)vfs {
    _directory = [directory copy];
    _vfs = std::move(vfs);
}

- (void)prepareAllWithProgress:(void (^)(NSUInteger, NSUInteger))progress
                    completion:(void (^)(NSUInteger, NSUInteger))completion {
    [self prepareDirectory:_directory ?: @"" progress:progress completion:completion];
}

- (void)prepareDirectory:(NSString*)directory
                progress:(void (^)(NSUInteger, NSUInteger))progress
              completion:(void (^)(NSUInteger, NSUInteger))completion {
    NSString* root = [directory copy];
    g_cancel_preparing = false;
    std::vector<std::string> missing;
    if (root.length) {
        for (const std::string& file : gp::list_video_files(root.UTF8String)) {
            NSString* name = @(file.c_str()).lastPathComponent;
            if (!prepared_movie(root, name, NO, nullptr) && !video_failed(root, name)) missing.push_back(file);
        }
    }
    if (missing.empty()) {
        if (completion) {
            dispatch_async(dispatch_get_main_queue(), ^{
                completion(0, 0);
            });
        }
        return;
    }
    dispatch_async(_queue, ^{
        NSUInteger converted = 0;
        NSUInteger failed = 0;
        for (size_t i = 0; i < missing.size(); ++i) {
            if (g_cancel_preparing) break;
            NSString* name = @(missing[i].c_str()).lastPathComponent;
            if (prepared_movie(root, name, YES, &g_cancel_preparing)) {
                ++converted;
            } else {
                ++failed;
            }
            if (progress) {
                const NSUInteger done = i + 1;
                const NSUInteger total = missing.size();
                dispatch_async(dispatch_get_main_queue(), ^{
                    progress(done, total);
                });
            }
        }
        if (completion) {
            dispatch_async(dispatch_get_main_queue(), ^{
                completion(converted, failed);
            });
        }
    });
}

- (void)cancelPreparing {
    g_cancel_preparing = true;
}

- (void)play:(NSString*)name
    screenBlend:(BOOL)screenBlend
    exitSession:(BOOL)exitSession
     completion:(void (^)(BOOL))completion {
    [self play:name screenBlend:screenBlend exitSession:exitSession started:nil completion:completion];
}

- (void)play:(NSString*)name
    screenBlend:(BOOL)screenBlend
    exitSession:(BOOL)exitSession
        started:(void (^)(void))started
     completion:(void (^)(BOOL))completion {
    if (_view || name.length == 0) {
        if (completion) completion(NO);
        return;
    }
    dispatch_async(_queue, ^{
        NSURL* movie = prepared_movie(self->_directory, name, NO, nullptr);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!movie) {
                NSLog(@"GothicPort: video file %@ not found (convert it in the launcher). Skipping", movie_name(name));
                if (completion) completion(NO);
                return;
            }
            if ([self start:movie completion:completion] && started) started();
        });
    });
}

- (CGImageRef)newBackground {
    if (!_vfs) return nullptr;
    const auto data = _vfs->read(gp::compiled_texture_name("VIDEOBACK.TGA"));
    if (data.empty()) return nullptr;
    gp::Image image;
    if (!gp::decode_ztex(data, image) || image.width == 0 || image.height == 0) return nullptr;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CFDataRef bytes = CFDataCreate(nullptr, image.rgba.data(), CFIndex(image.rgba.size()));
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(bytes);
    CGImageRef result = CGImageCreate(image.width, image.height, 8, 32, image.width * 4, space,
                                      kCGBitmapByteOrderDefault | kCGImageAlphaLast, provider, nullptr, false,
                                      kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    CFRelease(bytes);
    CGColorSpaceRelease(space);
    return result;
}

- (BOOL)start:(NSURL*)movie completion:(void (^)(BOOL))completion {
    UIWindow* window = key_window();
    if (!window) {
        if (completion) completion(NO);
        return NO;
    }
    [GameAudio.shared beginVideo];
    _completion = [completion copy];
    _window = [[UIWindow alloc] initWithWindowScene:window.windowScene];
    _window.windowLevel = UIWindowLevelNormal + 1;
    _window.backgroundColor = UIColor.blackColor;
    GameVideoController* controller = [[GameVideoController alloc] init];
    UIView* back = [[UIView alloc] initWithFrame:_window.bounds];
    back.backgroundColor = UIColor.blackColor;
    controller.view = back;
    CGImageRef background = [self newBackground];
    if (background) {
        back.layer.contents = (__bridge id)background;
        back.layer.contentsGravity = kCAGravityResize;
        CGImageRelease(background);
    }
    _view = [[GameVideoView alloc] initWithFrame:back.bounds];
    _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [back addSubview:_view];
    AVPlayerItem* item = [AVPlayerItem playerItemWithURL:movie];
    _player = [AVPlayer playerWithPlayerItem:item];
    AVPlayerLayer* layer = static_cast<AVPlayerLayer*>(_view.layer);
    layer.videoGravity = AVLayerVideoGravityResizeAspect;
    layer.player = _player;
    UITapGestureRecognizer* skip = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(skip)];
    skip.numberOfTapsRequired = 2;
    [_view addGestureRecognizer:skip];
    _window.rootViewController = controller;
    _window.hidden = NO;
    __weak GameVideo* weakSelf = self;
    _endObserver = [NSNotificationCenter.defaultCenter addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
                                                                   object:item
                                                                    queue:NSOperationQueue.mainQueue
                                                               usingBlock:^(NSNotification*) {
                                                                   [weakSelf finish];
                                                               }];
    [_player play];
    return YES;
}

- (void)skip {
    [self finish];
}

- (void)togglePause {
    if (!_player) return;
    if (_player.rate == 0.0f) {
        [_player play];
    } else {
        [_player pause];
    }
}

- (void)finish {
    if (!_view) return;
    if (_endObserver) [NSNotificationCenter.defaultCenter removeObserver:_endObserver];
    _endObserver = nil;
    [_player pause];
    static_cast<AVPlayerLayer*>(_view.layer).player = nil;
    _window.hidden = YES;
    _window.rootViewController = nil;
    _window = nil;
    _player = nil;
    _view = nil;
    [GameAudio.shared endVideo];
    void (^completion)(BOOL) = _completion;
    _completion = nil;
    if (completion) completion(YES);
}

@end

@implementation GameVideoPrepare

+ (NSUInteger)missingCountForGameAt:(NSString*)directory {
    if (directory.length == 0) return 0;
    NSUInteger missing = 0;
    for (const std::string& file : gp::list_video_files(directory.UTF8String)) {
        NSString* name = @(file.c_str()).lastPathComponent;
        if (!prepared_movie(directory, name, NO, nullptr) && !video_failed(directory, name)) ++missing;
    }
    return missing;
}

+ (void)cancel {
    [GameVideo.shared cancelPreparing];
}

+ (void)prepareGameAt:(NSString*)directory
             progress:(void (^)(NSUInteger, NSUInteger))progress
           completion:(void (^)(NSUInteger, NSUInteger))completion {
    [GameVideo.shared prepareDirectory:directory progress:progress completion:completion];
}

@end
