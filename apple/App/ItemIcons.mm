#import "ItemIcons.h"

#include "gp/scene.h"
#include "gp/texture.h"

#import <Metal/Metal.h>
#import <simd/simd.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr float kFlatLimit = 0.5f;
constexpr float kFlatTilt = -75;
constexpr float kUprightTilt = -20;
constexpr float kDiagonalRatio = 1.6f;
constexpr float kDiagonalSpin = 45;
constexpr float kZBiasScale = 400;
constexpr float kFill = 0.88f;
constexpr NSUInteger kIconPixels = 192;
constexpr CGFloat kIconScale = 3;

struct IconVertex {
    float position[3];
    float normal[3];
    float uv[2];
};

struct IconUniforms {
    simd_float4x4 transform;
    simd_float4x4 normal;
    simd_float4 light;
};

struct IconRange {
    NSUInteger first = 0;
    NSUInteger count = 0;
    std::string texture;
};

simd_float3x3 rotation(int axis, float degrees) {
    const float a = degrees * float(M_PI) / 180.0f;
    const float c = std::cos(a);
    const float s = std::sin(a);
    if (axis == 0) return simd_matrix(simd_make_float3(1, 0, 0), simd_make_float3(0, c, s), simd_make_float3(0, -s, c));
    if (axis == 1) return simd_matrix(simd_make_float3(c, 0, -s), simd_make_float3(0, 1, 0), simd_make_float3(s, 0, c));
    return simd_matrix(simd_make_float3(c, s, 0), simd_make_float3(-s, c, 0), simd_make_float3(0, 0, 1));
}

bool decode_image(const gp::Vfs& vfs, const std::string& name, gp::Image& out) {
    const auto data = vfs.read(gp::compiled_texture_name(name));
    return !data.empty() && gp::decode_ztex(data, out);
}

float item_tilt(simd_float3 extent) {
    const float flat = extent.y / std::max(std::max(extent.x, extent.z), 0.001f);
    const float upright = std::min(1.0f, flat / kFlatLimit);
    return kFlatTilt + (kUprightTilt - kFlatTilt) * upright;
}

}

@implementation GameUiItemIcons {
    std::shared_ptr<gp::Vfs> _vfs;
    id<MTLDevice> _device;
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _pipeline;
    id<MTLDepthStencilState> _depth;
    id<MTLTexture> _white;
    NSMutableDictionary<NSNumber*, UIImage*>* _cache;
    NSMutableDictionary<NSString*, id<MTLTexture>>* _textures;
    NSMutableSet<NSNumber*>* _pending;
    NSMutableSet<NSNumber*>* _missing;
    NSMutableArray<NSNumber*>* _animated;
    dispatch_queue_t _work;
    NSTimer* _spin;
    float _phase;
    BOOL _notifyQueued;
}

+ (instancetype)iconsWithVfs:(std::shared_ptr<gp::Vfs>)vfs {
    if (!vfs) return nil;
    GameUiItemIcons* icons = [[GameUiItemIcons alloc] init];
    icons->_vfs = std::move(vfs);
    if (![icons setUpMetal]) return nil;
    return icons;
}

- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    _cache = [NSMutableDictionary dictionary];
    _textures = [NSMutableDictionary dictionary];
    _pending = [NSMutableSet set];
    _missing = [NSMutableSet set];
    _animated = [NSMutableArray array];
    _work = dispatch_queue_create("dev.gothicport.itemicons", DISPATCH_QUEUE_SERIAL);
    return self;
}

- (BOOL)setUpMetal {
    _device = MTLCreateSystemDefaultDevice();
    if (!_device) return NO;
    _queue = [_device newCommandQueue];
    id<MTLLibrary> library = [_device newDefaultLibrary];
    id<MTLFunction> vertex = [library newFunctionWithName:@"item_icon_vertex"];
    id<MTLFunction> fragment = [library newFunctionWithName:@"item_icon_fragment"];
    if (!vertex || !fragment) return NO;
    MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.vertexFunction = vertex;
    descriptor.fragmentFunction = fragment;
    descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    NSError* error = nil;
    _pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!_pipeline) return NO;
    MTLDepthStencilDescriptor* depth = [[MTLDepthStencilDescriptor alloc] init];
    depth.depthCompareFunction = MTLCompareFunctionLess;
    depth.depthWriteEnabled = YES;
    _depth = [_device newDepthStencilStateWithDescriptor:depth];
    MTLTextureDescriptor* white = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                     width:1
                                                                                    height:1
                                                                                 mipmapped:NO];
    _white = [_device newTextureWithDescriptor:white];
    const uint8_t pixel[4] = {210, 205, 190, 255};
    [_white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:pixel bytesPerRow:4];
    return _depth != nil;
}

- (void)clear {
    [_cache removeAllObjects];
    [_pending removeAllObjects];
    [_missing removeAllObjects];
    [_animated removeAllObjects];
    [self stopSpin];
}

- (void)setAnimating:(BOOL)animating {
    _animating = animating;
    if (animating && _animated.count > 0) {
        [self startSpin];
    } else {
        [self stopSpin];
    }
}

- (void)startSpin {
    if (_spin) return;
    __weak GameUiItemIcons* weak = self;
    _spin = [NSTimer scheduledTimerWithTimeInterval:0.08
                                            repeats:YES
                                              block:^(NSTimer* timer) {
                                                  GameUiItemIcons* strong = weak;
                                                  if (!strong) {
                                                      [timer invalidate];
                                                      return;
                                                  }
                                                  [strong advanceSpin];
                                              }];
}

- (void)stopSpin {
    [_spin invalidate];
    _spin = nil;
}

- (void)advanceSpin {
    if (_animated.count == 0) {
        [self stopSpin];
        return;
    }
    _phase = std::fmod(_phase + 12.0f, 360.0f);
    for (NSNumber* key in _animated) [_cache removeObjectForKey:key];
    if (self.iconsReady) self.iconsReady();
}

- (UIImage*)iconForItem:(const gp::UiItem&)item {
    if (item.item < 0 || item.visual.empty()) return nil;
    NSNumber* key = @(item.item);
    if (UIImage* ready = _cache[key]) return ready;
    if ([_missing containsObject:key] || [_pending containsObject:key]) return nil;
    [_pending addObject:key];
    if (item.animate && ![_animated containsObject:key]) {
        [_animated addObject:key];
        if (self.animating) [self startSpin];
    }
    [self buildItem:item key:key];
    return nil;
}

- (void)buildItem:(const gp::UiItem&)item key:(NSNumber*)key {
    const std::string visual = item.visual;
    const int rotX = item.rot_x;
    const int rotY = item.rot_y;
    const int rotZ = item.rot_z;
    const float zbias = float(item.zbias);
    const float phase = item.animate ? _phase : -1;
    const CGFloat scale = kIconScale;
    const NSUInteger pixels = kIconPixels;
    __weak GameUiItemIcons* weak = self;
    dispatch_async(_work, ^{
        @autoreleasepool {
            GameUiItemIcons* strong = weak;
            if (!strong) return;
            UIImage* image = [strong renderVisual:visual
                                             rotX:rotX
                                             rotY:rotY
                                             rotZ:rotZ
                                            zbias:zbias
                                            phase:phase
                                           pixels:pixels
                                            scale:scale];
            dispatch_async(dispatch_get_main_queue(), ^{
                GameUiItemIcons* main = weak;
                if (!main) return;
                [main finishItem:key image:image];
            });
        }
    });
}

- (void)finishItem:(NSNumber*)key image:(UIImage*)image {
    [_pending removeObject:key];
    if (!image) {
        [_missing addObject:key];
        return;
    }
    _cache[key] = image;
    if (_notifyQueued) return;
    _notifyQueued = YES;
    __weak GameUiItemIcons* weak = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        GameUiItemIcons* strong = weak;
        if (!strong) return;
        strong->_notifyQueued = NO;
        if (strong.iconsReady) strong.iconsReady();
    });
}

- (id<MTLTexture>)textureNamed:(const std::string&)name {
    if (name.empty()) return _white;
    NSString* key = [NSString stringWithUTF8String:name.c_str()];
    if (id<MTLTexture> ready = _textures[key]) return ready;
    gp::Image image;
    if (!decode_image(*_vfs, name, image) || image.width == 0 || image.height == 0) {
        _textures[key] = _white;
        return _white;
    }
    MTLTextureDescriptor* descriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                           width:image.width
                                                          height:image.height
                                                       mipmapped:NO];
    descriptor.storageMode = MTLStorageModeShared;
    id<MTLTexture> texture = [_device newTextureWithDescriptor:descriptor];
    [texture replaceRegion:MTLRegionMake2D(0, 0, image.width, image.height)
               mipmapLevel:0
                 withBytes:image.rgba.data()
               bytesPerRow:image.width * 4];
    _textures[key] = texture;
    return texture;
}

- (UIImage*)renderVisual:(const std::string&)visual
                    rotX:(int)rotX
                    rotY:(int)rotY
                    rotZ:(int)rotZ
                   zbias:(float)zbias
                   phase:(float)phase
                  pixels:(NSUInteger)pixels
                   scale:(CGFloat)scale {
    const BOOL animate = phase >= 0;
    gp::ProtoMesh proto;
    if (!gp::load_visual_mesh(*_vfs, visual, proto) || proto.positions.empty()) return nil;

    std::vector<IconVertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<IconRange> ranges;
    for (const gp::ProtoSubmesh& sub : proto.submeshes) {
        if (sub.triangles.empty()) continue;
        IconRange range;
        range.first = indices.size();
        range.texture = sub.material.texture;
        const auto base = uint16_t(vertices.size());
        for (const gp::ProtoWedge& wedge : sub.wedges) {
            if (wedge.vertex >= proto.positions.size()) continue;
            const gp::Vec3& p = proto.positions[wedge.vertex];
            IconVertex vertex{};
            vertex.position[0] = p.x;
            vertex.position[1] = p.y;
            vertex.position[2] = p.z;
            vertex.normal[0] = wedge.normal.x;
            vertex.normal[1] = wedge.normal.y;
            vertex.normal[2] = wedge.normal.z;
            vertex.uv[0] = wedge.uv.x;
            vertex.uv[1] = wedge.uv.y;
            vertices.push_back(vertex);
        }
        for (const auto& triangle : sub.triangles) {
            for (size_t i = 0; i < triangle.size(); ++i) {
                indices.push_back(uint16_t(base + triangle[i]));
            }
        }
        range.count = indices.size() - range.first;
        ranges.push_back(std::move(range));
    }
    if (vertices.empty() || indices.empty() || vertices.size() > 65535) return nil;

    simd_float3 lo = simd_make_float3(vertices[0].position[0], vertices[0].position[1], vertices[0].position[2]);
    simd_float3 hi = lo;
    for (const IconVertex& vertex : vertices) {
        const simd_float3 p = simd_make_float3(vertex.position[0], vertex.position[1], vertex.position[2]);
        lo = simd_min(lo, p);
        hi = simd_max(hi, p);
    }
    const simd_float3 extent = hi - lo;

    simd_float3x3 model =
        simd_mul(rotation(2, float(-rotZ)), simd_mul(rotation(1, float(-rotY)), rotation(0, float(-rotX))));
    if (animate) model = simd_mul(rotation(1, phase), model);
    simd_float3x3 view = simd_mul(rotation(0, item_tilt(extent)), model);

    simd_float3 plo = simd_mul(view, simd_make_float3(vertices[0].position[0], vertices[0].position[1],
                                                      vertices[0].position[2]));
    simd_float3 phi = plo;
    for (const IconVertex& vertex : vertices) {
        const simd_float3 p = simd_mul(view, simd_make_float3(vertex.position[0], vertex.position[1],
                                                              vertex.position[2]));
        plo = simd_min(plo, p);
        phi = simd_max(phi, p);
    }
    simd_float3 span = phi - plo;
    const float ratio = std::max(span.x, span.y) / std::max(std::min(span.x, span.y), 0.001f);
    if (ratio > kDiagonalRatio) {
        view = simd_mul(rotation(2, span.x >= span.y ? kDiagonalSpin : -kDiagonalSpin), view);
        plo = simd_mul(view, simd_make_float3(vertices[0].position[0], vertices[0].position[1],
                                              vertices[0].position[2]));
        phi = plo;
        for (const IconVertex& vertex : vertices) {
            const simd_float3 p = simd_mul(view, simd_make_float3(vertex.position[0], vertex.position[1],
                                                                  vertex.position[2]));
            plo = simd_min(plo, p);
            phi = simd_max(phi, p);
        }
        span = phi - plo;
    }

    const simd_float3 centre = (plo + phi) * 0.5f;
    float fit = std::max(span.x, span.y);
    if (animate) fit = std::max(fit, std::max(span.z, std::max(extent.x, extent.z)));
    const float fitScale = 2.0f * kFill / std::max(fit, 0.001f) / (1.0f + zbias / kZBiasScale);
    const float depth = std::max(span.z, 0.001f);

    IconUniforms uniforms{};
    const simd_float3 c0 = simd_make_float3(view.columns[0].x, view.columns[0].y, view.columns[0].z);
    const simd_float3 c1 = simd_make_float3(view.columns[1].x, view.columns[1].y, view.columns[1].z);
    const simd_float3 c2 = simd_make_float3(view.columns[2].x, view.columns[2].y, view.columns[2].z);
    uniforms.transform.columns[0] =
        simd_make_float4(c0.x * fitScale, c0.y * fitScale, -c0.z / depth, 0);
    uniforms.transform.columns[1] =
        simd_make_float4(c1.x * fitScale, c1.y * fitScale, -c1.z / depth, 0);
    uniforms.transform.columns[2] =
        simd_make_float4(c2.x * fitScale, c2.y * fitScale, -c2.z / depth, 0);
    uniforms.transform.columns[3] =
        simd_make_float4(-centre.x * fitScale, -centre.y * fitScale, phi.z / depth, 1);
    uniforms.normal.columns[0] = simd_make_float4(c0.x, c0.y, c0.z, 0);
    uniforms.normal.columns[1] = simd_make_float4(c1.x, c1.y, c1.z, 0);
    uniforms.normal.columns[2] = simd_make_float4(c2.x, c2.y, c2.z, 0);
    uniforms.normal.columns[3] = simd_make_float4(0, 0, 0, 1);
    uniforms.light = simd_normalize(simd_make_float4(-0.35f, 0.45f, 0.82f, 0));

    MTLTextureDescriptor* colour = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                      width:pixels
                                                                                     height:pixels
                                                                                  mipmapped:NO];
    colour.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    colour.storageMode = MTLStorageModeShared;
    id<MTLTexture> target = [_device newTextureWithDescriptor:colour];
    MTLTextureDescriptor* depthTexture =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                           width:pixels
                                                          height:pixels
                                                       mipmapped:NO];
    depthTexture.usage = MTLTextureUsageRenderTarget;
    depthTexture.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depthBuffer = [_device newTextureWithDescriptor:depthTexture];
    if (!target || !depthBuffer) return nil;

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    pass.depthAttachment.texture = depthBuffer;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 1.0;

    id<MTLBuffer> vertexBuffer = [_device newBufferWithBytes:vertices.data()
                                                       length:vertices.size() * sizeof(IconVertex)
                                                      options:MTLResourceStorageModeShared];
    id<MTLBuffer> indexBuffer = [_device newBufferWithBytes:indices.data()
                                                      length:indices.size() * sizeof(uint16_t)
                                                     options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> commands = [_queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:_pipeline];
    [encoder setDepthStencilState:_depth];
    [encoder setVertexBuffer:vertexBuffer offset:0 atIndex:0];
    [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    for (const IconRange& range : ranges) {
        [encoder setFragmentTexture:[self textureNamed:range.texture] atIndex:0];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:range.count
                             indexType:MTLIndexTypeUInt16
                           indexBuffer:indexBuffer
                     indexBufferOffset:range.first * sizeof(uint16_t)];
    }
    [encoder endEncoding];
    [commands commit];
    [commands waitUntilCompleted];

    std::vector<uint8_t> rgba(pixels * pixels * 4, 0);
    [target getBytes:rgba.data()
         bytesPerRow:pixels * 4
          fromRegion:MTLRegionMake2D(0, 0, pixels, pixels)
         mipmapLevel:0];
    bool drawn = false;
    for (size_t i = 3; i < rgba.size() && !drawn; i += 4) drawn = rgba[i] != 0;
    if (!drawn) return nil;

    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(rgba.data(), pixels, pixels, 8, pixels * 4, space,
                                                 uint32_t(kCGImageAlphaPremultipliedLast) |
                                                     uint32_t(kCGBitmapByteOrder32Big));
    CGColorSpaceRelease(space);
    if (!context) return nil;
    CGImageRef cgImage = CGBitmapContextCreateImage(context);
    CGContextRelease(context);
    if (!cgImage) return nil;
    UIImage* image = [UIImage imageWithCGImage:cgImage
                                         scale:scale
                                   orientation:UIImageOrientationUp];
    CGImageRelease(cgImage);
    return image;
}

@end
