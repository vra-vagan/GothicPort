#import <Metal/Metal.h>

NS_ASSUME_NONNULL_BEGIN

@interface GpuProfiler : NSObject

- (nullable instancetype)initWithDevice:(id<MTLDevice>)device frames:(NSUInteger)frames;
- (void)beginFrame:(NSUInteger)slot;
- (void)attach:(MTLRenderPassDescriptor*)pass name:(const char*)name;
- (void)cpuPart:(const char*)name milliseconds:(double)milliseconds;
- (void)triangles:(size_t)triangles draws:(size_t)draws;
- (void)pass:(const char*)name drawnTriangles:(size_t)total draws:(size_t)draws;
- (void)endFrame:(id<MTLCommandBuffer>)commands cpu:(double)cpuMilliseconds wait:(double)waitMilliseconds;

@end

NS_ASSUME_NONNULL_END
