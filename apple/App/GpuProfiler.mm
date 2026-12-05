#import "GpuProfiler.h"

#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr NSUInteger kMaxPasses = 128;
constexpr NSUInteger kSamplesPerPass = 4;
constexpr double kReportSeconds = 2.0;

struct PassMark {
    const char* name;
    NSUInteger index;
};

struct PassTotal {
    std::string name;
    double vertex = 0;
    double fragment = 0;
    uint32_t count = 0;
};

struct CpuPart {
    const char* name;
    double milliseconds;
    double draws = 0;
};

struct CpuTotal {
    std::string name;
    double milliseconds = 0;
    double draws = 0;
};

struct Window {
    std::mutex mutex;
    std::vector<PassTotal> totals;
    std::vector<CpuTotal> cpu_parts;
    std::vector<CpuTotal> pass_triangles;
    double triangles = 0;
    double draws = 0;
    uint32_t frames = 0;
    double gpu = 0;
    double cpu = 0;
    double wait = 0;
    double upscale = 0;
    CFTimeInterval start = 0;
    CFTimeInterval calibration_time = 0;
    MTLTimestamp calibration_gpu = 0;
};

bool valid(uint64_t value) { return value != 0 && value != MTLCounterErrorValue; }

double ticks(uint64_t from, uint64_t to) { return valid(from) && valid(to) && to > from ? double(to - from) : 0.0; }

const char* thermal_name(NSProcessInfoThermalState state) {
    switch (state) {
        case NSProcessInfoThermalStateNominal: return "nominal";
        case NSProcessInfoThermalStateFair: return "fair";
        case NSProcessInfoThermalStateSerious: return "serious";
        case NSProcessInfoThermalStateCritical: return "critical";
    }
    return "unknown";
}

}

@implementation GpuProfiler {
    id<MTLDevice> _device;
    id<MTLCounterSampleBuffer> _samples;
    NSUInteger _slot;
    std::vector<std::vector<PassMark>> _marks;
    std::vector<CpuPart> _parts;
    std::vector<CpuPart> _passTriangles;
    const char* _currentPass;
    size_t _triangleMark;
    size_t _drawMark;
    size_t _triangles;
    size_t _draws;
    std::shared_ptr<Window> _window;
}

- (nullable instancetype)initWithDevice:(id<MTLDevice>)device frames:(NSUInteger)frames {
    if (![device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) {
        NSLog(@"GothicPort: profile: no stage boundary counter sampling on this GPU");
        return nil;
    }
    id<MTLCounterSet> timestamps = nil;
    for (id<MTLCounterSet> set in device.counterSets) {
        if ([set.name isEqualToString:MTLCommonCounterSetTimestamp]) timestamps = set;
    }
    if (!timestamps) {
        NSLog(@"GothicPort: profile: no timestamp counter set");
        return nil;
    }
    MTLCounterSampleBufferDescriptor* descriptor = [[MTLCounterSampleBufferDescriptor alloc] init];
    descriptor.counterSet = timestamps;
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.sampleCount = frames * kMaxPasses * kSamplesPerPass;
    NSError* error = nil;
    id<MTLCounterSampleBuffer> samples = [device newCounterSampleBufferWithDescriptor:descriptor error:&error];
    if (!samples) {
        NSLog(@"GothicPort: profile: no sample buffer: %@", error.localizedDescription);
        return nil;
    }
    self = [super init];
    if (!self) return nil;
    _device = device;
    _samples = samples;
    _marks.resize(frames);
    _window = std::make_shared<Window>();
    _window->start = CACurrentMediaTime();
    MTLTimestamp cpu = 0;
    [device sampleTimestamps:&cpu gpuTimestamp:&_window->calibration_gpu];
    _window->calibration_time = CACurrentMediaTime();
    NSLog(@"GothicPort: profile: on, %lu samples", (unsigned long)descriptor.sampleCount);
    return self;
}

- (void)beginFrame:(NSUInteger)slot {
    _slot = slot % _marks.size();
    _marks[_slot].clear();
    _parts.clear();
    _passTriangles.clear();
    _currentPass = nullptr;
    _triangleMark = 0;
    _drawMark = 0;
}

- (void)pass:(const char*)name drawnTriangles:(size_t)total draws:(size_t)draws {
    @synchronized(self) {
        [self passLocked:name drawnTriangles:total draws:draws];
    }
}

- (void)passLocked:(const char*)name drawnTriangles:(size_t)total draws:(size_t)draws {
    if (_currentPass && (total > _triangleMark || draws > _drawMark)) {
        bool found = false;
        for (CpuPart& part : _passTriangles) {
            if (std::strcmp(part.name, _currentPass) == 0) {
                part.milliseconds += double(total - _triangleMark);
                part.draws += double(draws - _drawMark);
                found = true;
            }
        }
        if (!found) _passTriangles.push_back(CpuPart{_currentPass, double(total - _triangleMark), double(draws - _drawMark)});
    }
    _currentPass = name;
    _triangleMark = total;
    _drawMark = draws;
}

- (void)cpuPart:(const char*)name milliseconds:(double)milliseconds {
    for (CpuPart& part : _parts) {
        if (std::strcmp(part.name, name) == 0) {
            part.milliseconds += milliseconds;
            return;
        }
    }
    _parts.push_back(CpuPart{name, milliseconds});
}

- (void)triangles:(size_t)triangles draws:(size_t)draws {
    [self pass:nullptr drawnTriangles:triangles draws:draws];
    _triangles = triangles;
    _draws = draws;
}

- (void)attach:(MTLRenderPassDescriptor*)pass name:(const char*)name {
    @synchronized(self) {
        [self attachLocked:pass name:name];
    }
}

- (void)attachLocked:(MTLRenderPassDescriptor*)pass name:(const char*)name {
    MTLRenderPassSampleBufferAttachmentDescriptor* attachment = pass.sampleBufferAttachments[0];
    std::vector<PassMark>& marks = _marks[_slot];
    if (marks.size() >= kMaxPasses) {
        attachment.sampleBuffer = nil;
        return;
    }
    const NSUInteger base = (_slot * kMaxPasses + marks.size()) * kSamplesPerPass;
    attachment.sampleBuffer = _samples;
    attachment.startOfVertexSampleIndex = base;
    attachment.endOfVertexSampleIndex = base + 1;
    attachment.startOfFragmentSampleIndex = base + 2;
    attachment.endOfFragmentSampleIndex = base + 3;
    marks.push_back(PassMark{name, base});
}

- (void)endFrame:(id<MTLCommandBuffer>)commands cpu:(double)cpuMilliseconds wait:(double)waitMilliseconds {
    const NSUInteger first = _slot * kMaxPasses * kSamplesPerPass;
    const std::vector<PassMark> marks = _marks[_slot];
    const std::vector<CpuPart> parts = _parts;
    const std::vector<CpuPart> passTriangles = _passTriangles;
    const double triangles = double(_triangles);
    const double draws = double(_draws);
    id<MTLCounterSampleBuffer> samples = _samples;
    id<MTLDevice> device = _device;
    std::shared_ptr<Window> window = _window;
    [commands addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
        NSData* data = marks.empty() ? nil : [samples resolveCounterRange:NSMakeRange(first, marks.size() * kSamplesPerPass)];
        const auto* values = data ? static_cast<const MTLCounterResultTimestamp*>(data.bytes) : nullptr;
        const size_t available = data ? data.length / sizeof(MTLCounterResultTimestamp) : 0;
        std::lock_guard<std::mutex> lock(window->mutex);
        uint64_t tonemapEnd = 0;
        uint64_t sharpenStart = 0;
        for (const PassMark& mark : marks) {
            const size_t at = mark.index - first;
            if (at + 3 >= available) break;
            if (std::strcmp(mark.name, "tonemap") == 0) tonemapEnd = values[at + 3].timestamp;
            if (std::strcmp(mark.name, "sharpen") == 0) sharpenStart = values[at].timestamp;
        }
        window->upscale += ticks(tonemapEnd, sharpenStart);
        for (const PassMark& mark : marks) {
            const size_t at = mark.index - first;
            if (at + 3 >= available) break;
            auto found = std::find_if(window->totals.begin(), window->totals.end(),
                                      [&](const PassTotal& t) { return t.name == mark.name; });
            if (found == window->totals.end()) {
                window->totals.push_back(PassTotal{mark.name});
                found = window->totals.end() - 1;
            }
            found->vertex += ticks(values[at].timestamp, values[at + 1].timestamp);
            found->fragment += ticks(values[at + 2].timestamp, values[at + 3].timestamp);
            ++found->count;
        }
        if (buffer.GPUEndTime > buffer.GPUStartTime) window->gpu += (buffer.GPUEndTime - buffer.GPUStartTime) * 1000.0;
        window->cpu += cpuMilliseconds;
        window->wait += waitMilliseconds;
        window->triangles += triangles;
        window->draws += draws;
        auto accumulate = [](std::vector<CpuTotal>& totals, const std::vector<CpuPart>& values) {
            for (const CpuPart& part : values) {
                auto total = std::find_if(totals.begin(), totals.end(), [&](const CpuTotal& t) { return t.name == part.name; });
                if (total == totals.end()) {
                    totals.push_back(CpuTotal{part.name});
                    total = totals.end() - 1;
                }
                total->milliseconds += part.milliseconds;
                total->draws += part.draws;
            }
        };
        accumulate(window->cpu_parts, parts);
        accumulate(window->pass_triangles, passTriangles);
        ++window->frames;
        const CFTimeInterval now = CACurrentMediaTime();
        const double elapsed = now - window->start;
        if (elapsed < kReportSeconds || window->frames == 0) return;
        MTLTimestamp cpu = 0;
        MTLTimestamp gpu = 0;
        [device sampleTimestamps:&cpu gpuTimestamp:&gpu];
        const CFTimeInterval sampled = CACurrentMediaTime();
        const double perTick = gpu > window->calibration_gpu
                                   ? (sampled - window->calibration_time) * 1000.0 / double(gpu - window->calibration_gpu)
                                   : 0.0;
        const double frames = double(window->frames);
        std::sort(window->totals.begin(), window->totals.end(),
                  [](const PassTotal& a, const PassTotal& b) { return a.vertex + a.fragment > b.vertex + b.fragment; });
        NSMutableString* line = [NSMutableString
            stringWithFormat:@"GothicPort: profile: %.1f fps  gpu %.2f ms  cpu %.2f ms  wait %.2f ms  thermal %s  |",
                             frames / elapsed, window->gpu / frames, window->cpu / frames, window->wait / frames,
                             thermal_name(NSProcessInfo.processInfo.thermalState)];
        double sum = 0;
        for (const PassTotal& t : window->totals) {
            const double vertex = t.vertex * perTick / frames;
            const double fragment = t.fragment * perTick / frames;
            sum += vertex + fragment;
            [line appendFormat:@"  %s %.2f (v %.2f f %.2f) x%.1f", t.name.c_str(), vertex + fragment, vertex, fragment,
                               double(t.count) / frames];
        }
        [line appendFormat:@"  | passes %.2f ms  upscale %.2f ms  | %.0fk tris  %.0f draws  | cpu", sum,
                           window->upscale * perTick / frames, window->triangles / frames / 1000.0, window->draws / frames];
        for (const CpuTotal& t : window->cpu_parts) [line appendFormat:@"  %s %.2f", t.name.c_str(), t.milliseconds / frames];
        std::sort(window->pass_triangles.begin(), window->pass_triangles.end(),
                  [](const CpuTotal& a, const CpuTotal& b) { return a.milliseconds > b.milliseconds; });
        [line appendString:@"  | tris/draws"];
        for (const CpuTotal& t : window->pass_triangles) {
            [line appendFormat:@"  %s %.0fk/%.0f", t.name.c_str(), t.milliseconds / frames / 1000.0, t.draws / frames];
        }
        NSLog(@"%@", line);
        window->cpu_parts.clear();
        window->pass_triangles.clear();
        window->triangles = 0;
        window->draws = 0;
        window->totals.clear();
        window->frames = 0;
        window->gpu = 0;
        window->cpu = 0;
        window->wait = 0;
        window->upscale = 0;
        window->start = now;
    }];
}

@end
