#import "WorldRenderer.h"
#import "GameOptions.h"
#import "Audio.h"
#import "Haptics.h"
#import "GpuProfiler.h"

#include "gp/barrier.h"
#include "gp/camera_def.h"
#include "gp/face.h"
#include "gp/graphics.h"
#include "gp/focus.h"
#include "gp/hero.h"
#include "gp/hero_world.h"
#include "gp/rain.h"
#include "gp/wind.h"
#include "gp/sky.h"
#include "gp/sky_pfx.h"
#include "gp/underwater.h"
#include "gp/zones.h"

#import <ImageIO/ImageIO.h>
#if !TARGET_OS_SIMULATOR
#import <MetalFX/MetalFX.h>
#endif
#import <QuartzCore/QuartzCore.h>

#include "gp/collision.h"
#include <atomic>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "gp/ground_map.h"
#include "gp/lightbake.h"
#include "gp/scene_cache.h"
#include "gp/rooms.h"
#include "gp/smooth.h"
#include "gp/font.h"
#include "gp/texture.h"
#include "gp/visual_fx.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct FrameUniforms {
    simd_float4x4 view_projection;
    simd_float4 camera_position;
    simd_float4 fog_color;
    simd_float4 fog_range;
    simd_float4 light_scale;
    simd_float4 camera_right;
    simd_float4 camera_up;
    simd_float4 camera_forward;
    simd_float4 daylight;
    simd_float4 wind;
    simd_float4 enhanced;
    simd_float4 sun_direction;
    simd_float4 sun_glow;
    simd_float4 sky_zenith;
    simd_float4 moon_direction;
    simd_float4 water_plane;
    simd_float4 viewport;
    simd_float4 underwater;
    simd_float4x4 shadow_matrix[2];
    simd_float4 shadow;
    simd_float4 restore;
    simd_float4 sway;
    simd_float4 mist;
    simd_float4 mist_map;
    simd_float4 sky_params;
    simd_float4 sky_low;
    simd_float4 sky_high;
    simd_float4 weather;
    simd_float4 roof_map;
    simd_float4 texturing;
    simd_float4 sun_light;
    simd_float4 sky_light;
    simd_float4 baked_sun;
    simd_float4 sun_aim;
    simd_float4 water_deep;
    simd_float4 water_light;
    simd_float4 water_sun;
    simd_float4 projection;
    simd_float4 toned_fog0;
    simd_float4 toned_fog1;
    simd_float4 toned_fog_params;
    simd_float4 toned_light;
    simd_float4 pushers[16];
    simd_float4 wave_area;
};

constexpr int kMaxLights = 32;
constexpr float kLightSwapMargin = 1000.0f;
constexpr float kLightReach = 5000.0f;
constexpr float kRoomAmbient = 0.5f;
constexpr float kRoomDirect = 0.45f;

constexpr int kMaxSpills = 12;
constexpr float kSpillReach = 5000.0f;
constexpr float kSpillGain = 3.0f;
constexpr float kLampReach = 1.6f;

struct CompositeUniforms {
    simd_float4 ray_x;
    simd_float4 ray_y;
    simd_float4 ray_z;
    simd_float4 light;
    simd_float4 light_color;
    simd_float4 min_shadow;
    simd_float4 strength;
    simd_float4 weather;
};

struct LightVolume {
    simd_float4 position_range;
    simd_float4 color;
    simd_int4 params;
};

struct PassFlags {
    bool shadow = false;
    bool cube = false;
    bool reflection = false;
    bool prepass = false;
    bool motion = false;
    NSUInteger faces = 1;
    std::vector<uint32_t> cutout;
};

thread_local PassFlags tPass;

constexpr float kLightVolumeReach = 10000.0f;
constexpr int kWaveSize = 512;
constexpr size_t kSnapshotWidth = 400;
constexpr float kWaveCell = 8.0f;
constexpr float kWaveStep = 1.0f / 60.0f;
constexpr int kWaveMaxSteps = 3;
constexpr float kWaveDamping = 0.985f;
constexpr float kWaveSpeed = 0.08f;
constexpr float kWaveRadius = 22.0f;
constexpr float kWaveImpulse = 0.45f;
constexpr float kWaveSpeedRef = 300.0f;
constexpr float kWaveIdle = 0.06f;
constexpr float kWaveSplash = 6.0f;
constexpr float kWaveReach = 1500.0f;
constexpr float kLadderStick = 0.5f;
constexpr float kSectorSlack = 50.0f;
constexpr float kFinishStill = 10.0f;
constexpr float kPlantPushSpeed = 300.0f;
constexpr float kPlantPushEase = 6.0f;
constexpr float kRingScale = 0.0225178f;
constexpr float kRingReach = 6000.0f;

struct WaterRing {
    simd_float3 at;
    float start = 0;
    float end = 0;
    float life = 0;
    float age = 0;
};

struct RingState {
    float timer = 0;
    simd_float3 last = {0, 0, 0};
    bool valid = false;
    std::array<simd_float3, 8> velocity{};
    uint32_t next = 0;
};
constexpr float kPlantPushReach = 2000.0f;
constexpr NSUInteger kCubeSize = 64;
constexpr int kCubeSlotCount = 40;
constexpr int kCubePoolSize = 256;
constexpr float kCubeMinRange = 300.0f;
constexpr float kCubeMaxRange = 3000.0f;
constexpr int kCubeUploadsPerFrame = 24;
constexpr size_t kCubeTexels = kCubeSize * kCubeSize * 6;
constexpr uint32_t kCubeMagic = 0x42435047;
constexpr uint32_t kCubeVersion = 1;
constexpr uint32_t kCubeBakeInstances = 4096;

struct CubeCaster {
    simd_float4 light;
    simd_int4 params;
};

struct CubeHeader {
    uint32_t magic;
    uint32_t version;
    uint64_t key;
    uint32_t count;
    uint32_t texels;
};

struct StaticPointLight {
    simd_float3 position;
    gp::LightInfo info;
    int32_t baked = -1;
    int32_t pool = -1;
};

std::vector<simd_float3> light_volume_sphere() {
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    const float raw[12][3] = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
                              {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    std::vector<simd_float3> v;
    for (const auto& r : raw) v.push_back(simd_normalize(simd_make_float3(r[0], r[1], r[2])));
    const int faces[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                              {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
                              {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    std::vector<simd_float3> triangles;
    for (const auto& f : faces) {
        const simd_float3 a = v[f[0]], b = v[f[1]], c = v[f[2]];
        const simd_float3 ab = simd_normalize(a + b), bc = simd_normalize(b + c), ca = simd_normalize(c + a);
        const simd_float3 parts[4][3] = {{a, ab, ca}, {ab, b, bc}, {ca, bc, c}, {ab, bc, ca}};
        for (const auto& tri : parts) triangles.insert(triangles.end(), {tri[0], tri[1], tri[2]});
    }
    float inner = 1.0f;
    for (size_t i = 0; i < triangles.size(); i += 3) {
        const simd_float3 n = simd_normalize(simd_cross(triangles[i + 1] - triangles[i], triangles[i + 2] - triangles[i]));
        inner = std::min(inner, std::fabs(simd_dot(n, triangles[i])));
    }
    for (auto& p : triangles) p /= inner;
    return triangles;
}

struct RoomLights {
    simd_uint4 count;
    simd_float4 params;
    simd_float4 spill_position_range[kMaxSpills];
    simd_float4 spill_direction[kMaxSpills];
    simd_float4 spill_color[kMaxSpills];
    simd_float4 spill_side[kMaxSpills];
    simd_float4 spill_up[kMaxSpills];
    simd_float4 spill_lamp[kMaxSpills * 2];
    simd_float4 spill_lamp_color[kMaxSpills * 2];
};


struct RoomLight {
    gp::LightInfo light;
    gp::Vec3 position;
    uint32_t room = 0;
    bool daylight = false;
};

constexpr float kRoomFlameRadius = 200.0f;
constexpr float kNightInterior = 1.0f;
constexpr float kSsaoRadius = 60.0f;
constexpr float kSsaoStrength = 1.2f;
constexpr float kSsaoDistance = 4000.0f;
constexpr float kHeatReach = 2500.0f;
constexpr float kHeatStrength = 0.045f;
constexpr float kHeatMerge = 60.0f;
constexpr float kFarBlurStart = 0.05f;
constexpr float kFarBlurEnd = 0.25f;
constexpr float kFarBlurAmount = 0.95f;
constexpr float kHeatRise = 2.0f;
constexpr float kMoonHaloKeep = 0.45f;
constexpr float kSkyMoonLight = 0.0005f;
constexpr float kSkyKnee = 0.8f;
constexpr float kSkyHaze = 0.55f;
constexpr float kSkyBandDay = 0.12f;
constexpr float kSkyBandNight = 0.35f;
constexpr float kSkyHighSunGlare = 0.35f;
constexpr float kSkyRainFlatten = 0.85f;
constexpr float kSunDisc = 6.0f;
constexpr float kMilkyWay = 0.3f;
constexpr float kAirglow = 0.025f;
constexpr float kCloudMoonLight = 0.45f;
constexpr float kCloudRainLight = 0.65f;
constexpr float kLightningRain = 0.5f;
constexpr float kReliefStone = 1.0f;
constexpr float kReliefWood = 0.8f;
constexpr float kReliefEarth = 0.6f;
constexpr float kBoltWidth = 0.0011f;
constexpr float kHeatSpread = 0.6f;
constexpr float kHeatRipple = 0.22f;
constexpr NSUInteger kShadowSize = 2048;
constexpr MTLPixelFormat kShadowFormat = MTLPixelFormatDepth16Unorm;
constexpr float kShadowExtent[2] = {2048.0f, 6144.0f};
constexpr float kShadowAhead = 0.3f;
constexpr float kShadowBack = 20000.0f;
constexpr float kShadowDepth = 40000.0f;
constexpr float kShadowSlope = 0.0025f;
constexpr float kShadowFilter[2] = {3.0f, 1.0f};
constexpr float kUpscaleSharpen = 0.5f;
constexpr float kSunBoost = 1.45f;
constexpr float kAmbientDim = 0.75f;
constexpr simd_float3 kSunTint = {1.08f, 1.0f, 0.86f};
constexpr float kSunAim = 0.85f;
constexpr float kSsaoSunLift = 0.9f;
constexpr uint32_t kHizWidth = 128;
constexpr uint32_t kHizHeight = 72;
constexpr float kHizBias = 0.00004f;
constexpr float kOcclusionNear = 1500.0f;
constexpr uint32_t kHizMaxTiles = 96;
constexpr int kSolidState = 3;
constexpr uint32_t kLightTileShift = 5;
constexpr float kUpscaleMipBias = -1.0f;
constexpr float kLodMinimum = 12000.0f;
constexpr float kLodShare = 0.4f;
constexpr float kLodMargin = 1500.0f;
constexpr float kShadowStrength = 0.55f;
constexpr float kRestoreFade[2] = {4000.0f, 5500.0f};
constexpr float kBakeOcclusionCell = 250.0f;
constexpr float kSwayFlutter = 1.5f;
constexpr float kSwaySettle = 5.0f;
constexpr float kSwayTurn = 3.0f;
constexpr float kMistDensity = 0.25f;
constexpr float kMistHeight = 400.0f;
constexpr float kMistReach = 30000.0f;
constexpr float kMistNoGround = -60000.0f;
constexpr NSUInteger kPointShadowSize = 512;
constexpr int kPointSlots = 2;
constexpr float kPointShadowReach = 2000.0f;
constexpr float kPointShadowNear = 30.0f;
constexpr float kPointShadowSpread = 1.08f;
constexpr float kPointShadowFade = 0.3f;
constexpr uint32_t kPointInstanceCapacity = 4096;
constexpr uint32_t kPointActorCapacity = 64;
constexpr int kFlameCubes = 24;
constexpr NSUInteger kFlameCubeSize = 128;
constexpr float kFlameFar = 3000.0f;
constexpr int kFlameBudget = 3;

struct SpillSource {
    RoomLight light;
    int group = -1;
};

struct Spill {
    gp::Opening opening;
    float range = 0;
    gp::Vec3 baked;
    gp::Vec3 night;
    std::vector<SpillSource> sources;
    std::vector<SpillSource> lamps;
};

struct DynamicLights {
    simd_uint4 count;
    simd_float4 position_range[kMaxLights];
    simd_float4 color[kMaxLights];
};

struct HeatSource {
    simd_float3 base;
    float height = 0;
    float width = 0;
    int32_t group = -1;
};

struct PointShadows {
    simd_float4 params;
    simd_float4 strength;
    simd_float4 light[kPointSlots];
    simd_float4 color[kPointSlots];
    simd_float4 actors[8];
};

constexpr int32_t kBakedLightKey = 1000000;
constexpr float kPointMinRange = 200.0f;

struct PointSlot {
    int32_t light = -1;
    float weight = 0;
    bool ready = false;
    float range = 0;
    simd_float3 position = {0, 0, 0};
    simd_float4 color = {0, 0, 0, 0};
    simd_float4x4 face[6];
};

struct DomeUniforms {
    simd_float4x4 rotation_projection;
    simd_float4 color;
    simd_float4 offset;
    simd_float4 horizon;
    simd_float4 zenith;
    simd_float4 params;
    simd_float4 light;
    simd_float4 light_color;
    simd_float4 uv_map;
    simd_float4 extra;
};

struct AtmosphereLights {
    simd_float4 sun;
    simd_float4 moon;
};

struct SkyComposite {
    simd_float4 params;
    simd_float4 low;
    simd_float4 high;
    simd_float4 fog;
};

struct BarrierUniforms {
    simd_float4x4 view_projection;
    simd_float4 camera;
    simd_float4 fog_color;
    simd_float4 fog_range;
    simd_float4 params;
};

struct SkyUniforms {
    simd_float4x4 inverse_view_projection;
    simd_float4 camera;
    simd_float4 horizon;
    simd_float4 sun;
    simd_float4 moon;
    simd_float4 planets;
    simd_float4 plane;
    simd_float4 layer[3];
    simd_float4 layer_color[3];
    simd_float4 glow_sun;
    simd_float4 glow_moon;
    simd_float4 extra;
    simd_float4 bolt[12];
    simd_float4 bolt_info;
    simd_float4 sun_color;
    simd_float4 moon_color;
};

template <typename T>
T animate(const std::vector<T>& keys, float fps, bool smooth, float time, T fallback, T (*lerp)(const T&, const T&, float)) {
    if (keys.empty() || fps <= 0) return keys.empty() ? fallback : keys.front();
    const float frame = time * fps;
    const size_t a = static_cast<size_t>(frame) % keys.size();
    if (!smooth) return keys[a];
    return lerp(keys[a], keys[(a + 1) % keys.size()], frame - std::floor(frame));
}

float lerp_float(const float& a, const float& b, float t) { return a + (b - a) * t; }

gp::Vec3 lerp_vec(const gp::Vec3& a, const gp::Vec3& b, float t) {
    return gp::Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

struct MaterialUniforms {
    simd_float4 tint;
    simd_float4 params;
    simd_float4 wave;
    simd_float4 environment;
    simd_float4 frame;
    simd_float4 surface;
    simd_float4 relief;
    simd_float4 water;
};

struct InstanceData {
    simd_float4 row0;
    simd_float4 row1;
    simd_float4 row2;
    simd_float4 light;
    simd_float4 wind_min;
    simd_float4 wind_scale;
    simd_float4 fade;
    simd_float4 sunlit;
};

enum class Blend : int { Opaque, Alpha, Additive };
enum class ObjectPass : int { Opaque, Blended, Fading };

struct MaterialState {
    uint32_t texture = UINT32_MAX;
    std::vector<uint32_t> frames;
    float fps = 0;
    Blend blend = Blend::Opaque;
    bool water = false;
    bool waterfall = false;
    MaterialUniforms uniforms{};
};

enum class WaterKind : int { None, Water, Fall };

WaterKind deep_water_kind(const gp::Material& material) {
    const std::string name = gp::to_upper_ascii(material.name);
    const bool fall = (name.starts_with("OWODWFALL") && name.find("COLLISION") == std::string::npos) ||
                      name == "NW_NATURE_LAKE01_WATERFALL_01";
    if (fall) {
        if (name.find("HITSURFACE") != std::string::npos) return WaterKind::None;
        if (name.find("FASTWATER") != std::string::npos || name.find("STONE") != std::string::npos) return WaterKind::Water;
        return WaterKind::Fall;
    }
    return material.group == gp::MaterialGroup::Water ? WaterKind::Water : WaterKind::None;
}

struct Frustum {
    simd_float4 planes[5];
};

struct WaterProbe {
    simd_float4 rect;
    simd_float4 center;
};

struct WaterProbeSet {
    WaterProbe probe[9];
};

struct ObjectDraw {
    uint32_t asset = 0;
    uint32_t first_instance = 0;
    uint32_t instance_count = 0;
    uint32_t level = 0;
};

uint32_t instance_lod(const gp::SceneGeometry& scene, uint32_t instance, const gp::LodView& view) {
    const gp::MeshInstance& item = scene.instances[instance];
    const gp::MeshAsset& asset = scene.assets[item.asset];
    if (asset.lod.vertices == 0) return 0;
    return gp::asset_lod(scene, asset, gp::Vec3{item.rows[3], item.rows[7], item.rows[11]}, view);
}

struct InstanceBucket {
    gp::Aabb bounds;
    gp::Aabb positions;
    float size_factor = 0;
    float far_scale = 0;
    std::vector<uint32_t> instances;
};

struct ActorCandidate {
    uint32_t index = 0;
    gp::Aabb bounds;
    float alpha = 0;
};

struct CpuLap {
    GpuProfiler* profiler = nil;
    CFTimeInterval last = 0;

    void operator()(const char* name) {
        if (!profiler) return;
        const CFTimeInterval now = CACurrentMediaTime();
        [profiler cpuPart:name milliseconds:(now - last) * 1000.0];
        last = now;
    }
    void restart() { last = CACurrentMediaTime(); }
};

struct MotionUniforms {
    simd_float4x4 inverse_jittered;
    simd_float4x4 jittered;
    simd_float4x4 current;
    simd_float4x4 previous;
    simd_float4 camera;
};

float halton(uint32_t index, uint32_t base) {
    float f = 1.0f;
    float r = 0.0f;
    while (index > 0) {
        f /= float(base);
        r += f * float(index % base);
        index /= base;
    }
    return r;
}

MTLVertexDescriptor* skinned_vertex_descriptor() {
    MTLVertexDescriptor* vertex = [MTLVertexDescriptor vertexDescriptor];
    for (int i = 0; i < gp::kMaxSkinWeights; ++i) {
        vertex.attributes[i].format = MTLVertexFormatFloat4;
        vertex.attributes[i].offset = offsetof(gp::SkinnedVertex, weighted_positions) + i * 16;
    }
    vertex.attributes[4].format = MTLVertexFormatUChar4;
    vertex.attributes[4].offset = offsetof(gp::SkinnedVertex, nodes);
    vertex.attributes[5].format = MTLVertexFormatFloat2;
    vertex.attributes[5].offset = offsetof(gp::SkinnedVertex, uv);
    vertex.attributes[6].format = MTLVertexFormatUInt4;
    vertex.attributes[6].offset = offsetof(gp::SkinnedVertex, normals);
    vertex.attributes[6].bufferIndex = 0;
    vertex.layouts[0].stride = sizeof(gp::SkinnedVertex);
    return vertex;
}

constexpr int kFramesInFlight = 3;
constexpr float kMoveSpeed = 2500.0f;
constexpr float kReflectReach = 4000.0f;
constexpr NSUInteger kProbeSize = 64;
constexpr uint32_t kMaxProbeCubes = 341;
constexpr uint32_t kProbesPerFrame = 8;
constexpr float kProbeLift = 100.0f;
constexpr float kProbeReach = 8000.0f;
constexpr float kProbeNear = 20.0f;
constexpr float kProbeContent = 100.0f;
constexpr uint32_t kProbeInstanceCapacity = 65536;
constexpr float kReflectObject = 130.0f;
constexpr float kWindReach = 4000.0f;
constexpr float kFocusEye = 100.0f;
constexpr float kFocusLabelLift = 200.0f;
constexpr float kFocusLabelGap = 40.0f;
constexpr float kFocusLabelModel = 1.6f;
constexpr float kFocusLabelCap = 100.0f;
constexpr float kFocusLabelBox = 0.82f;
constexpr float kFocusLabelShare = 0.027f;
constexpr float kTargetKeepMelee = 1341.6f;
constexpr float kTargetMeleeReach = 2.0f;
constexpr float kTargetLockReach = 5.0f;
constexpr float kTargetKeepRanged = 3354.1f;
constexpr float kLockSwipe = 5.0f;
constexpr float kApproachRun = 400.0f;
constexpr double kTapHold = 0.1;
constexpr float kHighlightRate = 3.0f;
constexpr float kLookHeadHeight = 160.0f;
constexpr float kFocusSample = 0.033f;
constexpr float kSmoothSamples = 10.0f;
constexpr float kSmoothSpread = 100000.0f;
constexpr float kFocusSamples = 2.0f;
constexpr float kFocusGapScale = 10000.0f;
constexpr float kFocusApproach = 0.1f;
constexpr float kFocusAcrossFloor = 0.1f;
constexpr float kFocusAcrossCap = 2.0f;
constexpr float kCameraMargin = 20.0f;
constexpr float kDeathTurn = 0.5f;
constexpr float kTouchTurnScale = 0.15f * 0.05f * 2.0f * 18.0f;
constexpr float kTouchTurnLimit = 300.0f;
constexpr float kTouchTurnStanding = 1.5f;
constexpr float kTouchTurnStrafing = 0.5f;
constexpr float kTouchElevation = 9.0f;
constexpr float kTouchElevationGain = 1.1f;
constexpr float kTouchElevationLimit = 30.0f;
constexpr float kInventoryTurn = 2.0f;
constexpr float kStickTurnRate = 3.6f * 2.0f * 18.0f * 1.5f;
constexpr float kStickTurnAnimated = 15.0f;
constexpr float kKeyTurnRate = 100.0f;
constexpr float kMouseTurnAnimated = 10.0f * 0.01f * 10.0f * kKeyTurnRate / 60.0f;
constexpr float kSwipeTurnAnimated = 25.0f;
constexpr float kStickSideways = 0.02f;
constexpr float kFlySpeed = 2000.0f;
constexpr float kDiveBack = 200.0f;
constexpr float kDiveUp = 60.0f;
constexpr float kDivePivot = 80.0f;
constexpr float kDiveSurfaceGap = 0.1f;
constexpr float kDiveSurfaceUp = 0.2095f;
constexpr float kDiveSurfaceBack = 0.9778f;
constexpr float kDiveChase = 5.0f;
constexpr float kDiveChaseTouch = 10.0f;
constexpr float kStickActive = 0.25f;
constexpr float kStickRun = 0.70f;
constexpr float kStickSettle = 0.06f;
constexpr double kStickFlip = 0.03;
constexpr float kStickTurnSector = 4.3f;
constexpr float kStickLevelSector = 22.0f;
constexpr float kStickArmedSector = 45.0f;
constexpr float kDiveSwipe = 0.15f;
constexpr float kDiveSwipeLimit = 90.0f;
constexpr float kDivePitchLimit = 80.0f;
constexpr float kCameraReset = 5000.0f;
constexpr float kEyeReach = 250.0f;
constexpr float kEyeSpan = 800.0f;
constexpr float kEyeFloor = 5.0f;
constexpr float kEyeNormalDrop = 30.0f;
constexpr float kEyeFightDrop = 50.0f;
constexpr float kEyeBlockedRaise = 20.0f;
constexpr float kEyeBlockedCap = 40.0f;
constexpr float kShoulderNear = 80.0f;
constexpr float kShoulderRange = 150.0f;
constexpr float kShoulderElevation = 85.0f;
constexpr float kShoulderAhead = 200.0f;
constexpr float kShoulderLift = 10.0f;
constexpr float kHeadLift = 10.0f;
constexpr float kHeadFallback = 80.0f;
constexpr float kFirstPersonLift = 10.0f;
constexpr float kFirstPersonAhead = 28.0f;
constexpr float kEyePointTime = 0.3f;
constexpr float kEyePointFresh = 0.15f;
constexpr size_t kEyePoints = 3;
constexpr float kFadeRange = 80.0f;
constexpr float kAlignDelay = 1.5f;
constexpr float kAlignDeadZone = 10.0f;
constexpr float kAlignLimit = 170.0f;
constexpr float kAlignFade = 120.0f;
constexpr float kAlignGain = 0.6f;
constexpr float kAlignMaxRate = 40.0f;
constexpr float kAlignEase = 60.0f;
constexpr float kAlignSideShare = 0.5f;
constexpr float kAlignStick = 0.2f;
constexpr float kAlignFullSpeed = 100.0f;
constexpr uint32_t kLabelGlyphs = 128;
constexpr uint32_t kDroppedBones = 64;
constexpr size_t kBoneActorSlack = 16;
constexpr uint32_t kEffectSsao = 0;
constexpr uint32_t kEffectHdr = 1;
constexpr uint32_t kEffectBloom = 2;
constexpr uint32_t kEffectGrading = 4;
constexpr uint32_t kEffectRelief = 5;
constexpr uint32_t kEffectSky = 6;
constexpr uint32_t kEffectFog = 7;
constexpr float kToneOffKnee = 0.9999f;
constexpr float kGodRayDistance = 900000.0f;
constexpr float kGodRayRain = 0.6f;
constexpr float kGodRayRainScale = 0.8333f;
constexpr float kGodRayRainStrength = 0.4f;
constexpr float kGodRayWeight = 0.85f;
constexpr float kGodRayEdge = 0.5f;
constexpr float kGodRayStep = 0.7f;
constexpr float kGodRayDecay = 0.9702f;
constexpr float kGodRayColor[3] = {1.0f, 0.8f, 0.6f};
constexpr float kHeroSpeed = 1.2f;
constexpr float kHeroTarget = 40.0f;
constexpr float kHeroBody = 100.0f;
constexpr float kHeroWalk = 0.45f;
constexpr float kHeroRunRaise = 0.52f;
constexpr float kHeroRunDrop = 0.36f;
constexpr float kHeroGaitHold = 0.25f;
constexpr float kLookYaw = 0.0115f;
constexpr float kLookPitch = 0.0085f;
constexpr float kDiveElevation = 75.0f;
constexpr float kLookTrack = 0.06f;
constexpr float kLookDecay = 0.13f;
constexpr float kLookStop = 0.09f;
constexpr float kLookLimit = 1.5f;
constexpr float kLookFollow = 0.06f;
constexpr float kRoomInside = 100.0f;
constexpr float kNear = 10.0f;
constexpr float kUnderwaterBlend[3] = {50.0f / 255.0f, 50.0f / 255.0f, 170.0f / 255.0f};
constexpr float kSunBlendFadeMs = 18000.0f;
constexpr float kSnowFallSpan = 0.1f;
constexpr float kCameraSectorTrace = 50000.0f;
constexpr float kCameraSectorSnap = 10.0f;
constexpr float kRainLightningChance = 0.7f;
constexpr float kSunBlendScale = 510.0f;
constexpr long kScreenBlendMinAlpha = 10;
constexpr float kWaterTravelPeriod = 2.0f / 0.0063f;
constexpr float kWaterSpeed = 1.8f;
constexpr float kFovX = 90.0f * float(M_PI) / 180.0f;
constexpr float kFovYLimit = 70.0f * float(M_PI) / 180.0f;
constexpr float kMaxPitch = 1.5f;
constexpr float kDegrees = float(M_PI) / 180.0f;
const simd_float3 kFogColor = {0.62f, 0.69f, 0.76f};

float fov_y(float aspect) {
    return std::min(2.0f * std::atan(std::tan(kFovX * 0.5f) / std::max(aspect, 0.25f)), kFovYLimit);
}

simd_float4x4 look_to_lh(simd_float3 eye, simd_float3 forward, simd_float3 up) {
    const simd_float3 z = simd_normalize(forward);
    const simd_float3 x = simd_normalize(simd_cross(up, z));
    const simd_float3 y = simd_cross(z, x);
    return simd_matrix(simd_make_float4(x.x, y.x, z.x, 0), simd_make_float4(x.y, y.y, z.y, 0),
                       simd_make_float4(x.z, y.z, z.z, 0),
                       simd_make_float4(-simd_dot(x, eye), -simd_dot(y, eye), -simd_dot(z, eye), 1));
}

simd_float4x4 perspective_reverse_z(float fovy, float aspect, float near, float far) {
    const float sy = 1.0f / std::tan(fovy * 0.5f);
    const float sx = sy / aspect;
    const float a = near / (near - far);
    const float b = near * far / (far - near);
    return simd_matrix(simd_make_float4(sx, 0, 0, 0), simd_make_float4(0, sy, 0, 0), simd_make_float4(0, 0, a, 1),
                       simd_make_float4(0, 0, b, 0));
}

Frustum make_frustum(simd_float4x4 m) {
    const simd_float4 r0 = simd_make_float4(m.columns[0].x, m.columns[1].x, m.columns[2].x, m.columns[3].x);
    const simd_float4 r1 = simd_make_float4(m.columns[0].y, m.columns[1].y, m.columns[2].y, m.columns[3].y);
    const simd_float4 r2 = simd_make_float4(m.columns[0].z, m.columns[1].z, m.columns[2].z, m.columns[3].z);
    const simd_float4 r3 = simd_make_float4(m.columns[0].w, m.columns[1].w, m.columns[2].w, m.columns[3].w);
    return Frustum{{r3 + r0, r3 - r0, r3 + r1, r3 - r1, r3 - r2}};
}

bool intersects(const Frustum& frustum, const gp::Aabb& box) {
    for (const simd_float4& plane : frustum.planes) {
        const float x = plane.x >= 0 ? box.max.x : box.min.x;
        const float y = plane.y >= 0 ? box.max.y : box.min.y;
        const float z = plane.z >= 0 ? box.max.z : box.min.z;
        if (plane.x * x + plane.y * y + plane.z * z + plane.w < 0) {
            return false;
        }
    }
    return true;
}

float distance_to(const gp::Aabb& box, simd_float3 p) {
    const float dx = std::max({box.min.x - p.x, 0.0f, p.x - box.max.x});
    const float dy = std::max({box.min.y - p.y, 0.0f, p.y - box.max.y});
    const float dz = std::max({box.min.z - p.z, 0.0f, p.z - box.max.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

uint16_t to_half(float v) {
    const _Float16 h = static_cast<_Float16>(v);
    uint16_t bits = 0;
    std::memcpy(&bits, &h, sizeof(bits));
    return bits;
}

float mist_level(float minutes, float rain) {
    const float hour = minutes / 60.0f;
    auto bell = [hour](float center, float width) {
        float d = std::fabs(hour - center);
        d = std::min(d, 24.0f - d);
        return std::exp(-d * d / (2.0f * width * width));
    };
    const float level = std::max({bell(6.0f, 1.3f), 0.45f * bell(20.5f, 1.5f), 0.3f * bell(1.0f, 3.0f)});
    return std::min(level + 0.5f * rain, 1.0f);
}

uint8_t plant_sway(const std::string& name) {
    const std::string upper = gp::to_upper_ascii(name);
    for (const char* word : {"STUMPF", "STAMM", "FIREPLACE", "FIREWOOD", "ROOT", "WURZEL", "DUCKWEED", "HANG", "WEB", "LOG"}) {
        if (upper.find(word) != std::string::npos) return 0;
    }
    for (const char* word : {"TREE", "TANNE", "BAUM", "PINE"}) {
        if (upper.find(word) != std::string::npos) return 1;
    }
    for (const char* word : {"GRASS", "FARNTEPPICH", "SIDEPLANT", "WEED", "REED", "SCHILF", "FLOWER", "BLUME", "WEIZEN", "KORN",
                             "WHEAT", "HALM", "PLANT"}) {
        if (upper.find(word) != std::string::npos) return 3;
    }
    for (const char* word : {"BUSH", "BUSCH", "FARN", "STRAUCH", "HECKE"}) {
        if (upper.find(word) != std::string::npos) return 2;
    }
    return 0;
}

simd_float4 light_color(uint32_t light) {
    const float scale = gp::kVertexLightScale / 255.0f;
    return simd_make_float4(((light >> 16) & 255) * scale, ((light >> 8) & 255) * scale, (light & 255) * scale,
                            ((light >> 24) & 255) / 255.0f);
}

MTLPixelFormat bc_format(gp::TexFormat format) {
    switch (format) {
        case gp::TexFormat::DXT1: return MTLPixelFormatBC1_RGBA;
        case gp::TexFormat::DXT2:
        case gp::TexFormat::DXT3: return MTLPixelFormatBC2_RGBA;
        case gp::TexFormat::DXT4:
        case gp::TexFormat::DXT5: return MTLPixelFormatBC3_RGBA;
        default: return MTLPixelFormatInvalid;
    }
}

MaterialState make_material_state(const gp::Material& material, std::unordered_map<std::string, uint32_t>& slots,
                                  std::vector<std::string>& names, const gp::Vfs& vfs) {
    MaterialState state;
    const WaterKind kind = deep_water_kind(material);
    if (material.alpha_function == gp::AlphaFunction::Add && kind == WaterKind::None) {
        state.blend = Blend::Additive;
    } else if (material.alpha_function == gp::AlphaFunction::Blend || kind != WaterKind::None) {
        state.blend = Blend::Alpha;
    }
    auto slot_for = [&](const std::string& compiled) {
        const auto [it, inserted] = slots.try_emplace(compiled, static_cast<uint32_t>(names.size()));
        if (inserted) {
            names.push_back(compiled);
        }
        return it->second;
    };
    float alpha = state.blend == Blend::Opaque ? 1.0f : std::max(material.color.a / 255.0f, 0.25f);
    simd_float3 tint = simd_make_float3(1, 1, 1);
    if (material.texture.empty()) {
        tint = simd_make_float3(material.color.r, material.color.g, material.color.b) / 255.0f;

    } else {
        const bool fast = gp::to_upper_ascii(material.name).find("FASTWATER") != std::string::npos &&
                          vfs.find(gp::compiled_texture_name("OWODWAT_A0.TGA"));
        state.texture = slot_for(gp::compiled_texture_name(fast ? std::string("OWODWAT_A0.TGA") : material.texture));
        std::string base = gp::to_upper_ascii(fast ? std::string("OWODWAT_A0.TGA") : material.texture);
        if (const auto dot = base.rfind('.'); dot != std::string::npos) base.resize(dot);
        if (material.texture_anim_fps > 0 && base.size() > 3 && base.ends_with("_A0")) {
            const std::string prefix = base.substr(0, base.size() - 1);
            for (int frame = 0; frame < 64; ++frame) {
                const std::string name = gp::compiled_texture_name(prefix + std::to_string(frame) + ".TGA");
                if (!vfs.find(name)) break;
                state.frames.push_back(slot_for(name));
            }
            state.fps = material.texture_anim_fps;
        }
    }
    state.uniforms.tint = simd_make_float4(tint, alpha);
    const bool unlit = state.blend != Blend::Opaque;
    float scroll_u = 0;
    float scroll_v = 0;
    if (material.texture_anim_map_mode != 0) {
        std::sscanf(material.texture_anim_map_dir.c_str(), "%f %f", &scroll_u, &scroll_v);
        scroll_u *= 1000.0f;
        scroll_v *= 1000.0f;
    }
    state.uniforms.params = simd_make_float4(unlit ? 0.01f : 0.5f, unlit ? 1.0f : 0.0f, scroll_u, scroll_v);
    if (material.wave_mode != 0 && material.wave_max_amplitude > 0 && material.wave_grid_size > 0) {
        static const float speeds[] = {0.0f, 1.0f, 2.0f, 4.0f};
        const float speed = speeds[std::min<uint32_t>(material.wave_speed, 3)];
        const bool sideways = material.wave_mode >= 3;
        state.uniforms.wave = simd_make_float4(material.wave_max_amplitude * 0.5f,
                                               6.2831853f / material.wave_grid_size, speed, sideways ? 1.0f : 0.0f);
    }
    if (material.environment_mapping && material.environment_mapping_strength > 0) {
        const bool water = material.group == gp::MaterialGroup::Water;
        state.uniforms.environment = simd_make_float4(material.environment_mapping_strength, water ? 1.0f : 0.0f, 0, 0);
    }
    state.water = kind != WaterKind::None;
    state.waterfall = kind == WaterKind::Fall;
    if (state.water) {
        state.uniforms.water = simd_make_float4(1.0f, state.waterfall ? 1.0f : 0.0f,
                                                material.texture_anim_map_mode != 0 ? 1.0f : 0.0f, 0.0f);
    }
    if (state.blend == Blend::Additive) state.uniforms.environment.z = 1.0f;
    if (state.blend == Blend::Opaque) state.uniforms.environment.w = 1.0f;
    const std::string texture = gp::to_upper_ascii(material.texture);
    bool leaves = state.blend == Blend::Opaque;
    for (const char* word : {"BARK", "ROOT", "STAMM", "RINDE", "WOOD", "TRUNK", "HOLZ"}) {
        if (texture.find(word) != std::string::npos) leaves = false;
    }
    state.uniforms.frame.z = leaves ? 1.0f : 0.0f;
    bool foliage = false;
    if (leaves && (material.group == gp::MaterialGroup::Undefined || material.group == gp::MaterialGroup::None)) {
        for (const char* word : {"TREE", "BRANCH", "LEAVE", "LEAF", "NEEDLE", "BUSH", "GRASS", "PLANT", "FARN", "FERN",
                                 "TANNE", "BLATT", "LAUB", "SCHILF", "REED", "FLOWER", "BLUME", "STRAUCH"}) {
            if (texture.find(word) != std::string::npos) foliage = true;
        }
    }
    state.uniforms.frame.w = foliage ? 1.0f : 0.0f;
    if (state.blend == Blend::Opaque && !unlit) {
        switch (material.group) {
            case gp::MaterialGroup::Earth: state.uniforms.surface = simd_make_float4(0.55f, 1, 0.6f, 0.3f); break;
            case gp::MaterialGroup::Stone: state.uniforms.surface = simd_make_float4(0.72f, 1, 1.0f, 0.25f); break;
            case gp::MaterialGroup::Wood: state.uniforms.surface = simd_make_float4(0.7f, 0, 0.5f, 0.18f); break;
            case gp::MaterialGroup::Metal: state.uniforms.surface = simd_make_float4(0.95f, 0, 1.0f, 0.06f); break;
            case gp::MaterialGroup::Snow: state.uniforms.surface = simd_make_float4(0.9f, 0, 0.4f, 0.1f); break;
            case gp::MaterialGroup::Water: break;
            default: state.uniforms.surface = simd_make_float4(foliage ? 0.85f : 0.78f, 0, 0.6f, 0); break;
        }
        if (!foliage) {
            switch (material.group) {
                case gp::MaterialGroup::Stone: state.uniforms.relief = simd_make_float4(kReliefStone, 1, 0, 0); break;
                case gp::MaterialGroup::Wood: state.uniforms.relief = simd_make_float4(kReliefWood, 1, 0, 0); break;
                case gp::MaterialGroup::Earth: state.uniforms.relief = simd_make_float4(kReliefEarth, 1, 0, 0); break;
                default: break;
            }
        }
    }
    return state;
}

constexpr size_t kHeldMorphBuffers = 64;
constexpr float kArrowDustSize = 0.5f;
constexpr float kLandDustShape = 0.2f;
constexpr float kLandDustDensity = 0.04f;
constexpr float kLandDustMin = 8.0f;
constexpr float kLandDustMax = 64.0f;

struct FaceBuffers {
    uint32_t asset = UINT32_MAX;
    id<MTLBuffer> buffers[kFramesInFlight];
    std::array<uint64_t, kFramesInFlight> frame{};
};

uint32_t fatness_bits(float fatness) {
    uint32_t bits = 0;
    std::memcpy(&bits, &fatness, sizeof(bits));
    return bits;
}

struct ActorUniforms {
    simd_uint4 bone_offset;
    simd_float4 light;
    simd_float4 params;
    simd_float4 sun;
};

struct SpriteVertex {
    float position[3];
    float uv[2];
    uint32_t color;
    float soft = 0;
    float frame_mix = 0;
};

struct SpriteFrame {
    uint32_t slot = 0;
    uint32_t next = 0;
    float mix = 0;
};

constexpr int kMaxHeat = 8;

struct SsaoParams {
    simd_float4 projection;
    simd_float4 config;
    simd_float4 texel;
    simd_float4x4 to_world;
    simd_float4x4 to_shadow;
    simd_float4 sun;
};

struct PostParams {
    simd_float4 bloom;
    simd_float4 tone;
    simd_float4 shafts;
    simd_float4 shaft_color;
    simd_float4 grade;
    simd_float4 underwater;
    simd_float4 ao;
    simd_float4 heat_params;
    simd_float4 heat[kMaxHeat];
    simd_float4 heat_depth[kMaxHeat];
    simd_float4 far_blur;
    simd_float4 glare;
    simd_float4 picture;
};

struct SpriteQuad {
    uint32_t texture = 0;
    uint32_t next = 0;
    float frame_mix = 0;
    uint8_t blend = 0;
    simd_float3 corners[4];
    uint32_t color = 0xFFFFFFFF;
    float soft = 0;
    bool corner_colors = false;
    uint32_t colors[4] = {};
};

constexpr size_t kMaxSprites = 16384;
constexpr float kArrowStripWidth = 10.0f;
constexpr float kEffectDistance = 4000.0f;
constexpr float kDecalDistance = 6000.0f;
constexpr float kGroundShadowDistance = 2500.0f;

uint32_t pack_rgba(float r, float g, float b, float a) {
    auto byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 255.0f) + 0.5f); };
    return byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
}

simd_float3 to_simd(const gp::Vec3& v) { return simd_make_float3(v.x, v.y, v.z); }

float smooth_step(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

id<MTLTexture> make_rgba_texture(id<MTLDevice> device, const gp::Image& image) {
    const uint32_t levels = 32 - __builtin_clz(std::max(image.width, image.height));
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:image.width
                                                                                         height:image.height
                                                                                      mipmapped:levels > 1];
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    if (!texture) {
        return nil;
    }
    gp::Image level = image;
    for (uint32_t l = 0; l < levels; ++l) {
        [texture replaceRegion:MTLRegionMake2D(0, 0, level.width, level.height)
                   mipmapLevel:l
                     withBytes:level.rgba.data()
                   bytesPerRow:level.width * 4];
        gp::Image next;
        next.width = std::max(1u, level.width / 2);
        next.height = std::max(1u, level.height / 2);
        next.rgba.resize(size_t(next.width) * next.height * 4);
        for (uint32_t y = 0; y < next.height; ++y) {
            for (uint32_t x = 0; x < next.width; ++x) {
                for (uint32_t c = 0; c < 4; ++c) {
                    uint32_t sum = 0;
                    for (uint32_t k = 0; k < 4; ++k) {
                        const uint32_t sx = std::min(level.width - 1, x * 2 + (k & 1));
                        const uint32_t sy = std::min(level.height - 1, y * 2 + (k >> 1));
                        sum += level.rgba[(size_t(sy) * level.width + sx) * 4 + c];
                    }
                    next.rgba[(size_t(y) * next.width + x) * 4 + c] = static_cast<uint8_t>((sum + 2) / 4);
                }
            }
        }
        level = std::move(next);
    }
    return texture;
}

bool astc_encode(const gp::Image& image, std::vector<uint8_t>& blocks) {
    if (image.width == 0 || image.height == 0) return false;
    const size_t row = size_t(image.width) * 4;
    std::vector<uint8_t> flipped(image.rgba.size());
    for (uint32_t y = 0; y < image.height; ++y) {
        std::memcpy(flipped.data() + size_t(image.height - 1 - y) * row, image.rgba.data() + size_t(y) * row, row);
    }
    CFDataRef pixels = CFDataCreate(nullptr, flipped.data(), CFIndex(flipped.size()));
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(pixels);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGImageRef picture = CGImageCreate(image.width, image.height, 8, 32, image.width * 4, space,
                                       CGBitmapInfo(kCGImageAlphaLast), provider, nullptr, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(provider);
    CFRelease(pixels);
    if (!picture) return false;
    CFMutableDataRef out = CFDataCreateMutable(nullptr, 0);
    CGImageDestinationRef destination = CGImageDestinationCreateWithData(out, CFSTR("org.khronos.astc"), 1, nullptr);
    bool ok = false;
    if (destination) {
        CGImageDestinationAddImage(destination, picture, nullptr);
        ok = CGImageDestinationFinalize(destination);
        CFRelease(destination);
    }
    CGImageRelease(picture);
    const size_t expected = size_t((image.width + 3) / 4) * ((image.height + 3) / 4) * 16;
    if (ok && size_t(CFDataGetLength(out)) == expected + 16) {
        const uint8_t* bytes = CFDataGetBytePtr(out);
        blocks.assign(bytes + 16, bytes + 16 + expected);
    } else {
        ok = false;
    }
    CFRelease(out);
    return ok;
}

id<MTLTexture> make_texture(id<MTLDevice> device, std::span<const std::byte> data, bool bc_supported, bool astc) {
    gp::ZTexInfo info;
    if (!gp::read_ztex_info(data, info)) {
        return nil;
    }
    const bool dxt = info.format == gp::TexFormat::DXT1 || info.format == gp::TexFormat::DXT3 || info.format == gp::TexFormat::DXT5;
    if (astc && !bc_supported && dxt) {
        const uint32_t max_levels = 32 - __builtin_clz(std::max(info.width, info.height));
        const uint32_t levels = std::min(info.mip_count, max_levels);
        std::vector<std::vector<uint8_t>> encoded(levels);
        bool ok = levels > 0;
        gp::Image image;
        for (uint32_t level = 0; level < levels && ok; ++level) {
            ok = gp::decode_ztex(data, image, level) && astc_encode(image, encoded[level]);
        }
        if (ok) {
            MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatASTC_4x4_LDR
                                                                                                  width:info.width
                                                                                                 height:info.height
                                                                                              mipmapped:levels > 1];
            descriptor.mipmapLevelCount = levels;
            descriptor.usage = MTLTextureUsageShaderRead;
            id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
            if (texture) {
                for (uint32_t level = 0; level < levels; ++level) {
                    const uint32_t w = std::max(1u, info.width >> level);
                    const uint32_t h = std::max(1u, info.height >> level);
                    [texture replaceRegion:MTLRegionMake2D(0, 0, w, h)
                               mipmapLevel:level
                                 withBytes:encoded[level].data()
                               bytesPerRow:((w + 3) / 4) * 16];
                }
                return texture;
            }
        }
    }
    const MTLPixelFormat compressed = bc_supported ? bc_format(info.format) : MTLPixelFormatInvalid;
    const bool direct = compressed != MTLPixelFormatInvalid;
    const uint32_t max_levels = 32 - __builtin_clz(std::max(info.width, info.height));
    const uint32_t levels = std::min(info.mip_count, max_levels);

    MTLTextureDescriptor* descriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:direct ? compressed : MTLPixelFormatRGBA8Unorm
                                                           width:info.width
                                                          height:info.height
                                                       mipmapped:levels > 1];
    descriptor.mipmapLevelCount = levels;
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    if (!texture) {
        return nil;
    }

    gp::Image image;
    for (uint32_t level = 0; level < levels; ++level) {
        const uint32_t w = std::max(1u, info.width >> level);
        const uint32_t h = std::max(1u, info.height >> level);
        if (direct) {
            const auto bytes = gp::ztex_level_data(data, info, level);
            const NSUInteger block = info.format == gp::TexFormat::DXT1 ? 8 : 16;
            const NSUInteger row = std::max(1u, (w + 3) / 4) * block;
            [texture replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:level withBytes:bytes.data() bytesPerRow:row];
        } else {
            if (!gp::decode_ztex(data, image, level)) {
                return nil;
            }
            [texture replaceRegion:MTLRegionMake2D(0, 0, w, h)
                       mipmapLevel:level
                         withBytes:image.rgba.data()
                       bytesPerRow:w * 4];
        }
    }
    return texture;
}

}

@implementation WorldRenderer {
    int32_t _pendingUse;
    gp::WeaponMode _useRedraw;
    BOOL _heroHolster;
    id<MTLDevice> _device;
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _worldPipelines[3];
    id<MTLRenderPipelineState> _objectPipelines[3];
    id<MTLRenderPipelineState> _deepWaterPipeline;
    id<MTLRenderPipelineState> _deepFallPipeline;
    id<MTLTexture> _waterScene;
    id<MTLTexture> _waterDepth;
    uint32_t _waterRippleSlot;
    bool _deepWaterFrame;
    float _waterTravel;
    float _waterRain;
    id<MTLRenderPipelineState> _reflectWorldPipeline;
    id<MTLRenderPipelineState> _reflectObjectPipeline;
    std::vector<simd_float4> _rangeWater;
    std::vector<int32_t> _rangeCell;
    std::vector<WaterProbe> _waterProbes;
    std::vector<int32_t> _cellProbe;
    std::vector<std::array<int32_t, 8>> _probeNeighbors;
    std::vector<uint32_t> _probePending;
    bool _waterProbesBuilt;
    id<MTLTexture> _probeCubes;
    id<MTLTexture> _probeDepth;
    id<MTLBuffer> _probeInstanceBuffers[kFramesInFlight];
    std::vector<gp::DrawRange> _drawRanges;
    std::vector<uint8_t> _rangeTerrain;
    std::vector<uint8_t> _cellCoarse;
    std::vector<std::vector<uint32_t>> _cellNeighbors;
    float _lodDistance;
    bool _lodReady;
    uint32_t _waterNormalSlot;
    uint32_t _waterDetailSlot;
    id<MTLDepthStencilState> _depthWrite;
    id<MTLDepthStencilState> _depthRead;
    id<MTLSamplerState> _albedoSampler;
    id<MTLSamplerState> _lightmapSampler;
    id<MTLTexture> _white;
    id<MTLTexture> _sceneDistance;
    gp::AtmosphereGlow _glow;
    DynamicLights _frameLights;
    std::vector<RoomLight> _roomLights;
    id<MTLTexture> _shadowMap;
    id<MTLRenderPipelineState> _shadowWorldPipeline;
    id<MTLRenderPipelineState> _shadowObjectPipeline;
    id<MTLRenderPipelineState> _shadowSkinnedPipeline;
    id<MTLDepthStencilState> _shadowDepth;
    id<MTLSamplerState> _shadowSampler;
    id<MTLBuffer> _shadowInstanceBuffers[kFramesInFlight];
    id<MTLBuffer> _shadowBoneBuffers[kFramesInFlight][2];
    id<MTLBuffer> _reflectBoneBuffers[kFramesInFlight];
    id<MTLRenderPipelineState> _reflectSkinnedPipeline;
    std::vector<uint32_t> _reflectRanges;
    NSUInteger _shadowSize;
    gp::FocusSetup _focusSetup;
    gp::Interaction* _interaction;
    std::vector<size_t> _actorNpcs;
    gp::WeaponMode _heldWeapon;
    gp::WeaponMode _heroMeleeMode;
    gp::WeaponMode _heroRangedMode;
    std::string _meleeVisual;
    std::string _rangedVisual;
    float _heroBreath;
    bool _heroBreathShown;
    uint32_t _heroDust;
    NSInteger _heroWaterRole;
    std::vector<uint8_t> _instanceHidden;
    gp::FocusPick _focus;
    std::vector<gp::FocusCandidate> _focusStatic;
    std::vector<gp::FocusCandidate> _focusNear;
    std::vector<gp::FocusCandidate> _focusDowned;
    uint32_t _heldAsset;
    std::shared_ptr<gp::WorldTriggers> _triggers;
    id<MTLComputePipelineState> _wavePipeline;
    id<MTLTexture> _waveTextures[3];
    simd_int2 _waveOrigins[3];
    int _waveCurrent;
    float _waveAccum;
    std::vector<simd_float4> _waveSources;
    std::vector<uint32_t> _instanceBucketOf;
    simd_float3 _tremorAmplitude;
    float _tremorIntensity;
    float _tremorRate;
    bool _tremorUp;
    simd_float3 _tremorOffset;
    NSString* _focusName;
    NSInteger _focusAgent;
    NSInteger _plunderAgent;
    gp::FocusKind _focusKindShown;
    uint32_t _focusIndexShown;
    uint32_t _selectedActor;
    BOOL _targetLocked;
    float _highlight;
    bool _heroLooking;
    gp::FocusKind _highlightKind;
    uint32_t _highlightVob;
    std::vector<uint8_t> _instanceHighlight;
    std::vector<uint32_t> _highlightList;
    gp::FocusSetup _focusMelee;
    gp::FocusSetup _focusRanged;
    gp::FocusSetup _focusMagic;
    gp::FocusSetup _focusMagicLive;
    bool _focusCombat;
    gp::ActionTarget _pendingAction;
    double _tapUntil[4];
    bool _pendingActive;
    gp::Font _labelFont;
    gp::TextLayout _labelLayout;
    id<MTLTexture> _labelAtlas;
    id<MTLRenderPipelineState> _labelPipeline;
    id<MTLBuffer> _labelQuads[kFramesInFlight];
    uint32_t _labelCount;
    simd_float2 _labelAnchor;
    bool _labelVisible;
    MTLPixelFormat _presentFormat;
    NSString* _watchName;
    CFTimeInterval _watchTime;
    std::vector<uint32_t> _shadowRanges[2];
    std::vector<ObjectDraw> _shadowDraws[2];
    std::vector<uint32_t> _shadowCounts;
    std::vector<ObjectDraw> _shadowMoving[2];
    bool _deferred;
    id<MTLTexture> _gbufferAlbedo;
    id<MTLTexture> _gbufferNormal;
    id<MTLRenderPipelineState> _compositePipeline;
    id<MTLRenderPipelineState> _lightVolumePipeline;
    id<MTLDepthStencilState> _depthBehind;
    id<MTLBuffer> _lightSphere;
    NSUInteger _lightSphereCount;
    std::vector<LightVolume> _lightVolumes;
    std::vector<int32_t> _lightVolumeStatic;
    std::vector<WaterRing> _waterRings;
    std::vector<RingState> _ringStates;
    uint32_t _ringSlot;
    float _ringLift;
    uint32_t _ringRandom;
    bool _astcSupported;
    gp::TonedSkyFrame _tonedSkyFrame;
    std::vector<uint8_t> _sectorActive;
    std::vector<simd_float4> _sectorBox;
    std::vector<gp::Aabb> _sectorBounds;
    std::vector<std::vector<uint32_t>> _sectorPortals;
    std::vector<uint32_t> _outdoorPortals;
    std::vector<uint8_t> _portalAlpha;
    std::vector<uint8_t> _portalOpen;
    std::vector<uint32_t> _portalFirst;
    std::vector<uint32_t> _portalCount;
    std::unordered_map<std::string, int32_t> _sectorLookup;
    std::unordered_map<uint64_t, std::vector<int32_t>> _pointSectors;
    std::vector<simd_float3> _pushPrev;
    std::vector<float> _pushMotion;
    id<MTLBuffer> _portalVertices;
    id<MTLRenderPipelineState> _portalPipeline;
    simd_float4x4 _sectorMatrix;
    id<MTLRenderPipelineState> _cubeWorldPipeline;
    id<MTLRenderPipelineState> _cubeObjectPipeline;
    id<MTLRenderPipelineState> _cubeSkinnedPipeline;
    id<MTLTexture> _cubeSlots;
    id<MTLTexture> _cubePool;
    id<MTLBuffer> _cubeStaging[kFramesInFlight];
    id<MTLBuffer> _cubeBoneBuffers[kFramesInFlight];
    id<MTLBuffer> _cubeInstances;
    std::vector<StaticPointLight> _staticPointLights;
    std::vector<int32_t> _poolOwner;
    std::vector<uint64_t> _poolStamp;
    uint64_t _cubeFrame;
    const uint16_t* _cubeData;
    void* _cubeMap;
    size_t _cubeMapSize;
    std::vector<uint16_t> _cubeMemory;
    bool _buildingCube;
    CompositeUniforms _composite;
    bool _pipelineCutout;
    bool _pipelineClip;
    id<MTLRenderPipelineState> _worldSolidPipeline;
    id<MTLRenderPipelineState> _objectSolidPipeline;
    std::vector<uint8_t> _textureCutout;
    id<MTLBuffer> _lightTiles[kFramesInFlight];
    simd_float4x4 _tileMatrix;
    uint32_t _tileWidth;
    uint32_t _tileHeight;
    uint32_t _tileColumns;
    uint32_t _tileRows;
    id<MTLTexture> _pointMap;
    id<MTLTexture> _pointStatic;
    id<MTLBuffer> _pointInstanceBuffers[kFramesInFlight];
    id<MTLBuffer> _pointBoneBuffers[kFramesInFlight];
    PointSlot _pointSlots[kPointSlots];
    PointShadows _pointShadows;
    std::vector<uint32_t> _pointRanges;
    std::vector<ObjectDraw> _pointDraws;
    uint32_t _pointCursor;
    id<MTLTexture> _flameCubes;
    struct {
        int32_t light = -1;
        uint32_t used = 0;
    } _flameSlots[kFlameCubes];
    uint32_t _flameFrame;
    bool _buildingShadow;
    bool _buildingDepthOnly;
    bool _buildingPrepass;
    bool _prepass;
    id<MTLRenderPipelineState> _prepassWorldPipeline;
    id<MTLRenderPipelineState> _prepassObjectPipeline;
    id<MTLDepthStencilState> _depthEqual;
    id<MTLRenderPipelineState> _shadowSolidWorldPipeline;
    id<MTLRenderPipelineState> _shadowSolidObjectPipeline;
    float _shadowStrength;
    simd_float4x4 _viewProjection;
    std::string _lightmapCachePath;
    uint64_t _lightmapCacheKey;
    float _restore;
    simd_float4 _sunGlare;
    float _swayStrength;
    simd_float2 _swayHeading;
    gp::GroundMap _ground;
    id<MTLTexture> _groundMap;
    gp::GroundMap _roof;
    id<MTLTexture> _roofMap;
    gp::Wetness _wet;
    float _weatherClock;
    float _flash;
    float _wetOverride;
    float _lightningInterval;
    double _lightningNext;
    double _lightningStart;
    uint32_t _lightningSeed;
    std::vector<simd_float4> _bolt;
    std::unique_ptr<gp::RoomIndex> _roomIndex;
    std::vector<std::vector<gp::Opening>> _roomOpenings;
    std::vector<uint32_t> _instanceRoom;
    std::vector<int8_t> _roomVisible;
    std::vector<gp::Aabb> _roomBounds;
    uint32_t _cameraRoom;
    NSInteger _cameraLocationHint;
    std::vector<Spill> _spills;
    gp::ColorGrade _grade;
    uint32_t _frameLightIndex[kMaxLights];
    std::vector<simd_float4> _lightHalos;
    std::vector<HeatSource> _heatSources;
    bool _hdr;
    MTLPixelFormat _sceneColorFormat;
    id<MTLTexture> _hdrColor;
    id<MTLTexture> _hdrMultisample;
    id<MTLTexture> _hdrDepth;
    id<MTLTexture> _bloom;
    NSMutableArray<id<MTLTexture>>* _bloomLevels;
    id<MTLRenderPipelineState> _bloomPrefilter;
    id<MTLRenderPipelineState> _bloomDown;
    id<MTLRenderPipelineState> _bloomUp;
    id<MTLRenderPipelineState> _tonemap;
    id<MTLRenderPipelineState> _ssaoPipeline;
    id<MTLRenderPipelineState> _ssaoBlurPipeline;
    id<MTLTexture> _depthResolved;
    id<MTLRenderPipelineState> _farPrefilter;
    id<MTLRenderPipelineState> _farDown;
    id<MTLTexture> _farHalf;
    id<MTLTexture> _farQuarter;
    id<MTLTexture> _ao;
    id<MTLTexture> _aoBlur;
    simd_float4 _projectionParams;
    id<MTLRenderPipelineState> _shaftsPipeline;
    id<MTLTexture> _skyMask;
    id<MTLTexture> _shafts;
    id<MTLTexture> _godMask;
    id<MTLRenderPipelineState> _godMaskPipeline;
    id<MTLRenderPipelineState> _godZoomPipeline;
    bool _godRays;
    simd_float4 _shaftSun;
    simd_float3 _shaftColor;
    id<MTLSamplerState> _postSampler;
    NSString* _capturePath;
    double _captureAfter;
    bool _captured;
    void (^_snapshotHandler)(UIImage*);
    bool _softParticles;
    NSUInteger _sampleCount;
    id<MTLTexture> _black;
    id<MTLTexture> _blackCube;
    uint32_t _environmentSlot;
    uint32_t _waterEnvironmentSlot;
    id<MTLTexture> _lightmaps;
    uint32_t _bakedLayers;
    float _night;
    id<MTLBuffer> _worldVertices;
    id<MTLBuffer> _worldIndices;
    id<MTLBuffer> _assetVertices;
    id<MTLBuffer> _assetIndices;
    id<MTLBuffer> _meshLodIndices;
    std::vector<uint32_t> _assetSlot;
    std::vector<uint32_t> _slotAsset;
    std::vector<uint32_t> _slotLevel;
    std::vector<uint8_t> _instanceLevel;
    std::vector<InstanceBucket> _instanceBuckets;
    gp::LodView _lodView;
    float _lodModifier;
    bool _lodEnabled;
    id<MTLBuffer> _instanceBuffers[kFramesInFlight];
    id<MTLBuffer> _morphVertices[kFramesInFlight];
    std::vector<gp::MorphPlayer> _morphPlayers;
    std::vector<uint32_t> _morphOffsets;
    std::vector<int32_t> _assetMorph;
    std::vector<uint8_t> _morphRunning;
    std::unordered_map<uint32_t, size_t> _morphOfVob;
    std::vector<gp::Vec3> _morphScratch;
    std::vector<std::vector<float>> _flareFades;
    float _sunFlareFade;
    float _aspect;
    gp::SkyState _skyFrame;
    dispatch_semaphore_t _frameSemaphore;
    NSUInteger _frameIndex;

    std::shared_ptr<const gp::World> _world;
    std::shared_ptr<const gp::SceneGeometry> _scene;
    std::shared_ptr<gp::ActorScene> _actors;
    std::shared_ptr<gp::NpcSimulation> _simulation;
    float _time;
    float _timeScale;
    std::shared_ptr<const gp::EffectScene> _effects;
    std::unique_ptr<gp::ParticleSimulator> _simulator;
    std::unique_ptr<gp::VisualFxSystem> _visualFx;
    std::shared_ptr<gp::Transform> _visualFxCamera;
    std::unique_ptr<gp::ShootingStars> _shootingStars;
    id<MTLRenderPipelineState> _barrierPipeline;
    id<MTLBuffer> _barrierBuffers[kFramesInFlight];
    gp::BarrierMesh _barrierMesh;
    gp::BarrierCycle _barrierCycle;
    gp::BarrierThunder _barrierThunder;
    id<MTLBuffer> _boltBuffers[kFramesInFlight];
    uint32_t _boltSlot;
    uint32_t _glowSlot;
    NSUInteger _boltVertexCount;
    NSUInteger _glowVertexCount;
    std::vector<gp::BarrierVertex> _barrierScratch;
    uint32_t _barrierSlot;
    bool _barrierVisible;
    bool _shootingStarVisible;
    bool _underwater;
    bool _forcedUnderwater;
    float _underwaterSurface;
    std::vector<simd_float4> _rangeWaterBox;
    double _underwaterStartMs;
    float _fovY;
    float _viewAspect;
    gp::UnderwaterSpecks _specks;
    std::vector<uint32_t> _effectTextureSlots;
    std::vector<SpriteQuad> _spriteQuads;
    id<MTLRenderPipelineState> _spritePipelines[3];
    id<MTLBuffer> _spriteVertices[kFramesInFlight];
    id<MTLBuffer> _spriteIndices;
    size_t _drawnSprites;
    std::vector<id<MTLBuffer>> _actorVertices;
    std::vector<id<MTLBuffer>> _actorIndices;
    std::vector<id<MTLBuffer>> _actorLodIndices;
    std::vector<std::vector<int32_t>> _actorRangeGroup;
    std::vector<std::vector<uint32_t>> _actorLevels;
    uint32_t _actorMaterialBase;
    id<MTLBuffer> _boneBuffers[kFramesInFlight];
    id<MTLRenderPipelineState> _skinnedPipeline;
    id<MTLRenderPipelineState> _skinnedFadePipeline;
    size_t _bonesPerActor;
    std::unordered_map<uint32_t, FaceBuffers> _faceBuffers;
    std::unordered_map<const gp::FaceAnimator*, FaceBuffers> _heldMorphBuffers;
    std::vector<gp::Vec3> _facePositions;
    size_t _boneActorCapacity;
    size_t _boneNodeCapacity;
    size_t _visibleActors;
    std::vector<std::vector<simd_float4>> _actorRows;
    std::vector<uint64_t> _actorRowsFrame;
    std::vector<ActorCandidate> _actorCandidates;
    uint64_t _actorCandidatesFrame;
    uint64_t _frameNumber;
    CFTimeInterval _startTime;
    std::shared_ptr<const gp::Vfs> _vfs;
    std::vector<MaterialState> _materials;
    std::vector<id<MTLTexture>> _textures;
    std::vector<InstanceData> _instanceData;
    std::vector<float> _instanceAlpha;
    std::vector<uint32_t> _visibleWorldRanges[2];
    std::vector<uint32_t> _visibleInstances;
    std::vector<uint32_t> _assetCounts;
    std::vector<ObjectDraw> _objectDraws;
    std::vector<ObjectDraw> _fadeDraws;

    NSString* _worldName;
    uint64_t _generation;
    NSUInteger _texturesLoaded;
    NSUInteger _texturesDone;
    NSUInteger _texturesWanted;
    std::unordered_map<std::string, uint32_t> _textureSlots;
    std::vector<std::string> _textureNames;
    size_t _actorMaterialCount;
    std::vector<id<MTLBuffer>> _heldVertices;
    std::vector<id<MTLBuffer>> _heldIndices;
    gp::SkySettings _sky;
    uint32_t _skySlots[6];
    uint32_t _skyFrameSlots[4][gp::kSkyMaxTextureFrames];
    gp::SkyTextureFrames _skyFrameCounts;
    gp::SkyPlaneFrame _planeFrame;
    std::shared_ptr<const gp::StaticLight> _collision;
    std::shared_ptr<const gp::StaticCollision> _objects;
    gp::CameraSetup _camera;
    gp::CameraModes _cameraModes;
    float _cameraZoom;
    simd_float3 _cameraFocus;
    simd_float3 _cameraEye;
    bool _cameraEyeSet;
    simd_float3 _cameraSmooth;
    BOOL _enhancedControls;
    float _diverPitch;
    float _stickActiveTime;
    bool _stickHeld[4];
    double _stickReleased[4];
    float _cameraAzimuth;
    simd_float3 _eyePoints[kEyePoints];
    size_t _eyePointNext;
    float _eyePointTime;
    bool _cameraPulled;
    float _heroFaded;
    BOOL _firstPerson;
    float _alignIdle;
    float _alignRate;
    float _rotOffsetEased;
    std::string _cameraMode;
    std::unique_ptr<gp::RainEffect> _rain;
    std::unique_ptr<gp::GlobalWind> _wind;
    uint32_t _shadowSlot;
    std::vector<simd_float2> _shadowSizes;
    gp::RainSchedule _rainSchedule;
    bool _rainEnabled;
    bool _gothic1;
    float _rainOverride;
    float _rainWeight;
    uint32_t _rainSlots[4];
    NSInteger _weatherType;
    float _worldMinY;
    float _worldMaxY;
    gp::WorldZones _zones;
    gp::ZoneState _zoneState;
    float _sightScale;
    float _vobFarScale;
    gp::GraphicsSettings _graphics;
    float _farClip;
    float _vobFar;
    id<MTLRenderPipelineState> _skyPipeline;
    id<MTLRenderPipelineState> _planetPipeline;
    id<MTLRenderPipelineState> _domePipelines[2];
    id<MTLBuffer> _domeVertices[4];
    id<MTLBuffer> _domeIndices[4];
    uint32_t _domeIndexCount[4];
    bool _domeReady;
    simd_float2 _domeOffsets[3];
    simd_float4 _domeUVMaps[3];
    id<MTLRenderPipelineState> _atmTransmittancePipeline;
    id<MTLRenderPipelineState> _atmMultiPipeline;
    id<MTLRenderPipelineState> _atmViewPipeline;
    id<MTLRenderPipelineState> _atmReferencePipeline;
    id<MTLRenderPipelineState> _atmSkyPipeline;
    id<MTLTexture> _atmSky;
    id<MTLTexture> _atmTransmittance;
    id<MTLTexture> _atmMulti;
    id<MTLTexture> _atmView;
    id<MTLTexture> _atmReference;
    bool _atmStatic;
    uint32_t _atmStep;
    uint32_t _milkyWaySlot;
    uint32_t _starDustSlot;
    uint32_t _grainSlot;
    std::vector<id<MTLTexture>> _relief;
    gp::SkyDomeFrame _domeFrame;
    id<MTLDepthStencilState> _depthSky;
    id<MTLDepthStencilState> _depthAlways;
    id<MTLRenderPipelineState> _screenBlendAlpha;
    id<MTLRenderPipelineState> _screenBlendAdd;
    float _sunBlendFade;
    std::vector<gp::LightInfo> _lightInfos;
    size_t _staticLightCount;
    std::vector<gp::Vec3> _lightPositions;
    std::vector<int32_t> _lightGroups;
    std::vector<uint8_t> _lightOff;
    std::unordered_map<int32_t, size_t> _lightOfVob;
    std::vector<uint8_t> _lightCastsStatic;
    id<MTLBuffer> _cubeFrameInstances[kFramesInFlight];
    std::vector<uint8_t> _groupStates;
    float _clockMinutes;
    bool _oldWorld;
    BOOL _bcSupported;
    simd_float3 _position;
    float _yaw;
    float _pitch;
    bool _cutsceneOn;
    bool _cutsceneFrozen;
    simd_float3 _cutsceneSaved;
    float _cutsceneSavedYaw;
    float _cutsceneSavedPitch;
    simd_float3 _cutsceneUp;
    float _cutsceneFov;
    simd_float2 _lookDelta;
    simd_float2 _lookSpeed;
    bool _heroRunning;
    double _heroGaitTime;
    float _lookYaw;
    float _lookPitch;
    size_t _heroActor;
    std::unique_ptr<gp::HeroController> _hero;
    std::shared_ptr<gp::HeroWorld> _heroWorld;
    std::shared_ptr<const gp::HeroWorld> _surfaceWorld;
    size_t _takenCursor;
    simd_float2 _scriptMove;
    simd_float3 _scriptStick;
    CFTimeInterval _lastFrame;
    CFTimeInterval _statsStart;
    NSUInteger _statsFrames;
    std::atomic<float> _gpuMilliseconds;
    std::atomic<float> _gpuAverage;
    GpuProfiler* _profiler;
    bool _upscale;
    bool _temporal;
    uint32_t _effectOff;
    id<MTLRenderPipelineState> _stretchPipeline;
    id<MTLRenderPipelineState> _picturePipeline;
    id<MTLTexture> _pictureSource;
    simd_float4 _pictureRamp;
    bool _pictureOn;
    bool _pictureRedirect;
    bool _sunModel;
    float _sunFraction;
    float _lastDelta;
    simd_float4x4 _shadowNear;
    float _shadowTexel;
#if !TARGET_OS_SIMULATOR
    id<MTLFXTemporalScaler> _scaler;
#endif
    id<MTLTexture> _ldr;
    id<MTLTexture> _motion;
    id<MTLTexture> _upscaled;
    id<MTLRenderPipelineState> _motionPipeline;
    id<MTLRenderPipelineState> _actorMotionPipeline;
    id<MTLRenderPipelineState> _sharpenPipeline;
    id<MTLRenderPipelineState> _hizPipeline;
    id<MTLTexture> _hiz[kFramesInFlight];
    simd_float4x4 _hizMatrix[kFramesInFlight];
    std::vector<float> _hizDepth;
    simd_float4x4 _hizView;
    bool _hizReady;
    id<MTLDepthStencilState> _motionDepth;
    simd_float4x4 _jitteredViewProjection;
    simd_float4x4 _previousViewProjection;
    simd_float2 _jitter;
    uint32_t _jitterIndex;
    bool _historyReset;
    simd_float3 _lastPosition;
    std::vector<simd_float3> _actorPrevious;
    std::atomic<size_t> _drawCalls;
    std::atomic<size_t> _drawnTriangles;
    dispatch_queue_t _encodeQueue;
    dispatch_group_t _encodeGroup;
    uint64_t _actorSyncFrame;
    id<MTLLibrary> _library;
    gp::GraphicsSettings _requestedGraphics;
    std::vector<uint32_t> _instanceRoomAll;
    bool _stillFrame;
}

- (BOOL)enhancedControls {
    return _enhancedControls;
}

- (void)setEnhancedControls:(BOOL)enhancedControls {
    if (_enhancedControls == enhancedControls) return;
    _enhancedControls = enhancedControls;
    _lookYaw = _yaw;
    _lookDelta = simd_make_float2(0, 0);
}

- (void)applyGraphics:(const gp::GraphicsSettings&)graphics view:(MTKView*)view {
    if (gp::same_graphics(graphics, _requestedGraphics)) {
        [self drawStill:view];
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    [self finishGpuWork];
    const gp::GraphicsSettings before = _graphics;
    const gp::GraphicsSettings previous = _requestedGraphics;
    _requestedGraphics = graphics;
    _graphics = graphics;
    if (![self configureGraphics:view]) {
        NSLog(@"GothicPort: graphics settings failed, keeping the previous ones");
        _requestedGraphics = previous;
        _graphics = previous;
        [self configureGraphics:view];
    }
    if (_world && _scene) [self refreshWorldGraphics:before];
    NSLog(@"GothicPort: graphics applied in %.0f ms (%s)",
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
          _graphics.enhanced ? "enhanced" : "original");
    [self drawStill:view];
}

- (void)drawStill:(MTKView*)view {
    if (!view || !view.paused || !_scene) return;
    _stillFrame = true;
    [view draw];
    _stillFrame = false;
}

- (void)finishGpuWork {
    dispatch_group_wait(_encodeGroup, DISPATCH_TIME_FOREVER);
    id<MTLCommandBuffer> fence = [_queue commandBuffer];
    [fence commit];
    [fence waitUntilCompleted];
}

- (void)releaseGraphics {
    for (int i = 0; i < 3; ++i) {
        _worldPipelines[i] = nil;
        _objectPipelines[i] = nil;
        _spritePipelines[i] = nil;
    }
    _worldSolidPipeline = nil;
    _objectSolidPipeline = nil;
    _prepassWorldPipeline = nil;
    _prepassObjectPipeline = nil;
    _reflectWorldPipeline = nil;
    _reflectObjectPipeline = nil;
    _reflectSkinnedPipeline = nil;
    _deepWaterPipeline = nil;
    _deepFallPipeline = nil;
    _wavePipeline = nil;
    for (auto& texture : _waveTextures) texture = nil;
    _waveCurrent = 0;
    _waveAccum = 0;
    _skinnedPipeline = nil;
    _skinnedFadePipeline = nil;
    _shadowWorldPipeline = nil;
    _shadowObjectPipeline = nil;
    _shadowSolidWorldPipeline = nil;
    _shadowSolidObjectPipeline = nil;
    _shadowSkinnedPipeline = nil;
    _cubeWorldPipeline = nil;
    _cubeObjectPipeline = nil;
    _cubeSkinnedPipeline = nil;
    _shadowMap = nil;
    _pointMap = nil;
    _pointStatic = nil;
    _flameCubes = nil;
    for (auto& buffer : _pointInstanceBuffers) buffer = nil;
    _shadowDepth = nil;
    _shadowSampler = nil;
    _pointShadows = PointShadows{};
    _compositePipeline = nil;
    _lightVolumePipeline = nil;
    _lightSphere = nil;
    _lightSphereCount = 0;
    _lightVolumes.clear();
    _depthBehind = nil;
    _cubeSlots = nil;
    _cubePool = nil;
    for (auto& buffer : _cubeStaging) buffer = nil;
    for (auto& buffer : _cubeFrameInstances) buffer = nil;
    _cubeInstances = nil;
    _poolOwner.clear();
    _poolStamp.clear();
    _stretchPipeline = nil;
    _picturePipeline = nil;
    _pictureSource = nil;
    _motionPipeline = nil;
    _actorMotionPipeline = nil;
    _sharpenPipeline = nil;
    _motionDepth = nil;
    _skyPipeline = nil;
    _planetPipeline = nil;
    _domePipelines[0] = nil;
    _domePipelines[1] = nil;
    _barrierPipeline = nil;
    _screenBlendAlpha = nil;
    _screenBlendAdd = nil;
    _portalPipeline = nil;
    _atmTransmittancePipeline = nil;
    _atmMultiPipeline = nil;
    _atmViewPipeline = nil;
    _atmReferencePipeline = nil;
    _atmSkyPipeline = nil;
    _atmSky = nil;
    _atmTransmittance = nil;
    _atmMulti = nil;
    _atmView = nil;
    _atmReference = nil;
    _atmStatic = false;
    _atmStep = 0;
    _bloomPrefilter = nil;
    _bloomDown = nil;
    _bloomUp = nil;
    _tonemap = nil;
    _shaftsPipeline = nil;
    _godMaskPipeline = nil;
    _godZoomPipeline = nil;
    _farPrefilter = nil;
    _farDown = nil;
    _hizPipeline = nil;
    for (auto& texture : _hiz) texture = nil;
    _hizDepth.clear();
    _hizReady = false;
    _ssaoPipeline = nil;
    _ssaoBlurPipeline = nil;
    _hdrColor = nil;
    _hdrMultisample = nil;
    _hdrDepth = nil;
    _waterScene = nil;
    _waterDepth = nil;
    _depthResolved = nil;
    _motion = nil;
    _ldr = nil;
    _upscaled = nil;
#if !TARGET_OS_SIMULATOR
    _scaler = nil;
#endif
    _farHalf = nil;
    _farQuarter = nil;
    _ao = nil;
    _aoBlur = nil;
    _bloom = nil;
    _bloomLevels = nil;
    _skyMask = nil;
    _shafts = nil;
    _godMask = nil;
    _sceneDistance = nil;
    _gbufferAlbedo = nil;
    _gbufferNormal = nil;
    _probeCubes = nil;
    _probeDepth = nil;
    _waterProbesBuilt = false;
    _albedoSampler = nil;
}

- (void)refreshWorldGraphics:(const gp::GraphicsSettings&)before {
    [self updateViewDistance];
    if (before.water != _graphics.water) {
        [self uploadSceneGeometry];
        [self encodeWaterDepth];
    }
    if (before.ground_mist != _graphics.ground_mist) [self buildGroundMist];
    if (before.wet_surfaces != _graphics.wet_surfaces) [self buildRoofMap];
    const bool lighting = before.interior_light != _graphics.interior_light;
    const bool instances = lighting || before.wind_sway != _graphics.wind_sway;
    if (instances) [self buildInstanceData];
    if (lighting) [self buildInteriorLight];
    if (instances) [self applyInteriorInstanceLight];
    if (lighting) {
        [self bakeWorldLight];
    } else {
        [self bakeLightCubes:*_world];
        [self clearCubePool];
    }
    if (_graphics.detail_texture) _grainSlot = [self textureSlot:gp::kDetailGrainTexture];
    if (_graphics.enhanced_sky) {
        _milkyWaySlot = [self textureSlot:gp::kMilkyWayTexture];
        _starDustSlot = [self textureSlot:gp::kStarDustTexture];
    }
    if (_graphics.water) {
        _waterNormalSlot = [self textureSlot:gp::kWaterNormalTexture];
        _waterDetailSlot = [self textureSlot:gp::kWaterDetailTexture];
        _waterRippleSlot = [self textureSlot:gp::kWaterRippleTexture];
    }
    if (before.normal_maps != _graphics.normal_maps) [self refreshRelief];
    _waterRings.clear();
    _ringStates.clear();
    _swayStrength = 0;
    _historyReset = true;
}

- (uint32_t)textureSlot:(const std::string&)name {
    const auto [it, inserted] = _textureSlots.try_emplace(name, static_cast<uint32_t>(_textureNames.size()));
    if (!inserted) return it->second;
    _textureNames.push_back(name);
    _textures.resize(_textureNames.size(), nil);
    _relief.resize(_textureNames.size(), nil);
    _textureCutout.resize(_textureNames.size(), 1);
    [self loadTextures:{name} first:it->second generation:_generation relief:{}];
    return it->second;
}

- (void)refreshRelief {
    for (auto& texture : _relief) texture = nil;
    if (!_graphics.normal_maps || !_vfs) return;
    std::vector<uint32_t> slots;
    std::vector<uint8_t> wanted(_textureNames.size(), 0);
    for (const MaterialState& state : _materials) {
        if (state.uniforms.relief.x <= 0 || state.texture >= wanted.size() || wanted[state.texture]) continue;
        if (gp::is_generated_texture(_textureNames[state.texture])) continue;
        wanted[state.texture] = 1;
        slots.push_back(state.texture);
    }
    if (slots.empty()) return;
    std::vector<std::string> names;
    for (uint32_t slot : slots) names.push_back(_textureNames[slot]);
    const auto vfs = _vfs;
    id<MTLDevice> device = _device;
    const uint64_t generation = _generation;
    __weak WorldRenderer* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        dispatch_apply(names.size(), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t item) {
            gp::Image albedo;
            if (!gp::decode_ztex(vfs->read(names[item]), albedo, 0)) return;
            const gp::Image map = gp::relief_map(albedo);
            if (map.width == 0) return;
            id<MTLTexture> bumps = make_rgba_texture(device, map);
            if (!bumps) return;
            const uint32_t slot = slots[item];
            dispatch_async(dispatch_get_main_queue(), ^{
                WorldRenderer* strongSelf = weakSelf;
                if (!strongSelf || strongSelf->_generation != generation || !strongSelf->_graphics.normal_maps) return;
                if (slot < strongSelf->_relief.size()) strongSelf->_relief[slot] = bumps;
            });
        });
    });
}

- (BOOL)replaceScene:(std::shared_ptr<const gp::SceneGeometry>)scene view:(MTKView*)view {
    if (!scene || !_scene || !_world || scene == _scene) return NO;
    if (scene->instances.size() != _scene->instances.size() || scene->materials.size() != _scene->materials.size() ||
        scene->assets.size() != _scene->assets.size() || scene->morph_assets.size() != _scene->morph_assets.size()) {
        NSLog(@"GothicPort: rebuilt scene does not match the loaded one, kept until the next load");
        return NO;
    }
    const auto start = std::chrono::steady_clock::now();
    [self finishGpuWork];
    _scene = scene;
    [self uploadSceneGeometry];
    [self buildInstanceData];
    [self encodeWaterDepth];
    [self buildGroundMist];
    [self buildRoofMap];
    [self buildRooms];
    [self buildInteriorLight];
    [self applyInteriorInstanceLight];
    [self bakeWorldLight];
    _shadowCounts.assign(scene->assets.size(), 0);
    _assetCounts.assign(_slotAsset.size() * 2, 0);
    _historyReset = true;
    NSLog(@"GothicPort: scene geometry replaced in %.0f ms",
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    [self drawStill:view];
    return YES;
}

- (nullable instancetype)initWithView:(MTKView*)view {
    self = [super init];
    if (!self) {
        return nil;
    }
    _pendingUse = -1;
    _device = view.device;
    if (!_device) {
        return nil;
    }
    _queue = [_device newCommandQueue];
    _bcSupported = _device.supportsBCTextureCompression && !std::getenv("GP_NO_BC");
    _astcSupported = [_device supportsFamily:MTLGPUFamilyApple2] && !std::getenv("GP_NO_ASTC");
    _frameSemaphore = dispatch_semaphore_create(kFramesInFlight);
    _encodeQueue = dispatch_queue_create("dev.gothicport.encode",
                                         dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_CONCURRENT, QOS_CLASS_USER_INTERACTIVE, 0));
    _encodeGroup = dispatch_group_create();
    if (std::getenv("GP_PROFILE")) _profiler = [[GpuProfiler alloc] initWithDevice:_device frames:kFramesInFlight];
    _gpuMilliseconds = 0;
    _gpuAverage = 0;

    _graphics = app_graphics_settings();
    _requestedGraphics = _graphics;
    const char* enhancedControls = std::getenv("GP_ENHANCED_CONTROLS");
    _enhancedControls = enhancedControls ? std::atoi(enhancedControls) != 0 : [NSUserDefaults.standardUserDefaults boolForKey:@"enhanced_controls"];
    if (const char* watch = std::getenv("GP_WHY")) _watchName = [NSString stringWithUTF8String:watch].uppercaseString;
    _presentFormat = view.colorPixelFormat;
    _focusAgent = -1;
    _weatherType = 1;
    _plunderAgent = -1;
    _selectedActor = UINT32_MAX;
    _highlightVob = UINT32_MAX;
    if (const char* capture = std::getenv("GP_CAPTURE")) {
        _capturePath = [NSString stringWithUTF8String:capture];
        if (![_capturePath isAbsolutePath]) {
            NSString* documents = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
            _capturePath = [documents stringByAppendingPathComponent:_capturePath];
        }
        const char* after = std::getenv("GP_CAPTURE_AFTER");
        _captureAfter = after ? std::strtod(after, nullptr) : 12.0;
        view.framebufferOnly = NO;
    }
    view.clearDepth = 0.0;
    view.clearColor = MTLClearColorMake(kFogColor.x, kFogColor.y, kFogColor.z, 1.0);
    _library = [_device newDefaultLibrary];
    if (![self configureGraphics:view]) return nil;
    id<MTLLibrary> library = _library;
    MTLVertexDescriptor* labelVertex = [MTLVertexDescriptor vertexDescriptor];
    labelVertex.attributes[0].format = MTLVertexFormatFloat2;
    labelVertex.attributes[0].offset = 0;
    labelVertex.attributes[1].format = MTLVertexFormatFloat2;
    labelVertex.attributes[1].offset = 8;
    labelVertex.layouts[0].stride = 16;
    MTLRenderPipelineDescriptor* label = [[MTLRenderPipelineDescriptor alloc] init];
    label.vertexFunction = [library newFunctionWithName:@"label_vertex"];
    label.fragmentFunction = [library newFunctionWithName:@"label_fragment"];
    label.vertexDescriptor = labelVertex;
    label.colorAttachments[0].pixelFormat = _presentFormat;
    label.colorAttachments[0].blendingEnabled = YES;
    label.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    label.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    label.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
    label.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    NSError* labelError = nil;
    _labelPipeline = [_device newRenderPipelineStateWithDescriptor:label error:&labelError];
    if (!_labelPipeline) NSLog(@"GothicPort: label pipeline %@", labelError);
    for (int i = 0; i < kFramesInFlight; ++i) {
        _labelQuads[i] = [_device newBufferWithLength:kLabelGlyphs * 6 * 16 options:MTLResourceStorageModeShared];
    }
    std::vector<uint32_t> quad_indices(kMaxSprites * 6);
    for (uint32_t q = 0; q < kMaxSprites; ++q) {
        const uint32_t base = q * 4;
        const uint32_t pattern[6] = {base, base + 1, base + 2, base + 2, base + 1, base + 3};
        std::copy(pattern, pattern + 6, quad_indices.begin() + q * 6);
    }
    _spriteIndices = [self bufferWithBytes:quad_indices.data() length:quad_indices.size() * sizeof(uint32_t)];
    for (auto& buffer : _spriteVertices) {
        buffer = [_device newBufferWithLength:kMaxSprites * 4 * sizeof(SpriteVertex)
                                      options:MTLResourceStorageModeShared];
    }
    _startTime = CACurrentMediaTime();

    MTLDepthStencilDescriptor* depth = [[MTLDepthStencilDescriptor alloc] init];
    depth.depthCompareFunction = MTLCompareFunctionGreater;
    depth.depthWriteEnabled = YES;
    _depthWrite = [_device newDepthStencilStateWithDescriptor:depth];
    depth.depthWriteEnabled = NO;
    _depthRead = [_device newDepthStencilStateWithDescriptor:depth];
    depth.depthCompareFunction = MTLCompareFunctionEqual;
    _depthEqual = [_device newDepthStencilStateWithDescriptor:depth];
    depth.depthCompareFunction = MTLCompareFunctionGreaterEqual;
    _depthSky = [_device newDepthStencilStateWithDescriptor:depth];
    depth.depthCompareFunction = MTLCompareFunctionAlways;
    _depthAlways = [_device newDepthStencilStateWithDescriptor:depth];
    for (uint32_t& slot : _skySlots) slot = UINT32_MAX;
    for (auto& frames : _skyFrameSlots) {
        for (uint32_t& slot : frames) slot = UINT32_MAX;
    }
    _skyFrameCounts = {1, 1, 1, 1};
    for (uint32_t& slot : _rainSlots) slot = UINT32_MAX;
    _rainOverride = -1;
    _clockMinutes = 600;
    _sightScale = 1;
    _vobFarScale = 1;
    _farClip = gp::kSkyFarZ;
    _vobFar = gp::kSkyFarZ;

    MTLSamplerDescriptor* sampler = [[MTLSamplerDescriptor alloc] init];
    sampler.minFilter = MTLSamplerMinMagFilterLinear;
    sampler.magFilter = MTLSamplerMinMagFilterLinear;
    sampler.mipFilter = MTLSamplerMipFilterNotMipmapped;
    sampler.sAddressMode = MTLSamplerAddressModeClampToEdge;
    sampler.tAddressMode = MTLSamplerAddressModeClampToEdge;
    sampler.maxAnisotropy = 1;
    _lightmapSampler = [_device newSamplerStateWithDescriptor:sampler];
    _postSampler = [_device newSamplerStateWithDescriptor:sampler];

    const uint32_t white_pixel = 0xFFFFFFFF;
    MTLTextureDescriptor* white = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                     width:1
                                                                                    height:1
                                                                                 mipmapped:NO];
    _white = [_device newTextureWithDescriptor:white];
    [_white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&white_pixel bytesPerRow:4];
    const uint32_t black_pixel = 0xFF000000;
    _black = [_device newTextureWithDescriptor:white];
    [_black replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&black_pixel bytesPerRow:4];
    MTLTextureDescriptor* cube = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                       size:1
                                                                                  mipmapped:NO];
#if !TARGET_OS_SIMULATOR
    cube.textureType = MTLTextureTypeCubeArray;
    cube.arrayLength = 1;
#endif
    _blackCube = [_device newTextureWithDescriptor:cube];
    const uint32_t clear_pixel = 0;
    for (NSUInteger face = 0; face < 6; ++face) {
        [_blackCube replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 slice:face withBytes:&clear_pixel bytesPerRow:4 bytesPerImage:4];
    }
    white.textureType = MTLTextureType2DArray;
    white.arrayLength = 1;
    _lightmaps = [_device newTextureWithDescriptor:white];
    [_lightmaps replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:0
                    withBytes:&white_pixel
                  bytesPerRow:4
                bytesPerImage:4];
    return self;
}

- (BOOL)configureGraphics:(MTKView*)view {
    [self releaseGraphics];
    id<MTLLibrary> library = _library;
    _pipelineCutout = true;
    _pipelineClip = false;
    _buildingShadow = false;
    _buildingDepthOnly = false;
    _buildingPrepass = false;
    _buildingCube = false;
    _sampleCount = _graphics.msaa && [_device supportsTextureSampleCount:4] ? 4 : 1;
    _upscale = _graphics.upscale && _graphics.hdr;
#if TARGET_OS_SIMULATOR
    _temporal = false;
#else
    _temporal = _upscale && std::getenv("GP_UPSCALE_TEMPORAL") && [MTLFXTemporalScalerDescriptor supportsDevice:_device];
#endif
    _prepass = std::getenv("GP_PREPASS") != nullptr;
    _deferred = _graphics.enhanced && _graphics.deferred_lighting && _graphics.hdr && !_prepass;
    _historyReset = true;
    if (_upscale) {
        _sampleCount = 1;
        view.framebufferOnly = NO;
    } else if (!_capturePath && !_snapshotHandler) {
        view.framebufferOnly = YES;
    }
    _hdr = _graphics.hdr;
    _sceneColorFormat = _hdr ? MTLPixelFormatRGBA16Float : view.colorPixelFormat;
    view.sampleCount = _hdr ? 1 : _sampleCount;
    _softParticles = _graphics.soft_particles;
    view.depthStencilPixelFormat = _hdr ? MTLPixelFormatInvalid : MTLPixelFormatDepth32Float;
    if (_softParticles && ![self spritePipelineWithLibrary:library view:view blend:0]) {
        NSLog(@"GothicPort: framebuffer fetch unsupported, soft particles off");
        _softParticles = false;
        _graphics.soft_particles = false;
    }
    if (_sampleCount > 1) _deferred = false;
    if (_deferred) {
        _graphics.interior_light = false;
        _graphics.bicubic_lightmaps = false;
    }
    if (_deferred) {
        MTLRenderPipelineDescriptor* composite = [[MTLRenderPipelineDescriptor alloc] init];
        composite.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        composite.fragmentFunction = [library newFunctionWithName:@"deferred_composite"];
        composite.colorAttachments[0].pixelFormat = _sceneColorFormat;
        composite.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        [self addDistanceAttachment:composite write:false];
        NSError* compositeError = nil;
        _compositePipeline = [_device newRenderPipelineStateWithDescriptor:composite error:&compositeError];
        if (!_compositePipeline) {
            NSLog(@"GothicPort: deferred lighting unavailable: %@", compositeError);
            _deferred = false;
        }
    }
    if (_deferred) {
        MTLRenderPipelineDescriptor* volume = [[MTLRenderPipelineDescriptor alloc] init];
        volume.vertexFunction = [library newFunctionWithName:@"light_volume_vertex"];
        volume.fragmentFunction = [library newFunctionWithName:@"deferred_point_light"];
        volume.colorAttachments[0].pixelFormat = _sceneColorFormat;
        volume.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        [self addDistanceAttachment:volume write:false];
        NSError* volumeError = nil;
        _lightVolumePipeline = [_device newRenderPipelineStateWithDescriptor:volume error:&volumeError];
        if (!_lightVolumePipeline) NSLog(@"GothicPort: light volume pipeline failed: %@", volumeError);
        const std::vector<simd_float3> sphere = light_volume_sphere();
        std::vector<float> packed;
        for (const simd_float3& p : sphere) packed.insert(packed.end(), {p.x, p.y, p.z});
        _lightSphere = [_device newBufferWithBytes:packed.data() length:packed.size() * sizeof(float) options:MTLResourceStorageModeShared];
        _lightSphereCount = sphere.size();
        MTLDepthStencilDescriptor* behind = [[MTLDepthStencilDescriptor alloc] init];
        behind.depthCompareFunction = MTLCompareFunctionLess;
        behind.depthWriteEnabled = NO;
        _depthBehind = [_device newDepthStencilStateWithDescriptor:behind];
        MTLTextureDescriptor* cubes = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                         width:kCubeSize
                                                                                        height:kCubeSize
                                                                                     mipmapped:NO];
        cubes.textureType = MTLTextureType2DArray;
        cubes.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        cubes.storageMode = MTLStorageModePrivate;
        cubes.arrayLength = NSUInteger(kCubeSlotCount) * 6;
        _cubeSlots = [_device newTextureWithDescriptor:cubes];
        cubes.usage = MTLTextureUsageShaderRead;
        cubes.arrayLength = NSUInteger(kCubePoolSize) * 6;
        _cubePool = [_device newTextureWithDescriptor:cubes];
        for (int i = 0; i < kFramesInFlight; ++i) {
            _cubeStaging[i] = [_device newBufferWithLength:kCubeUploadsPerFrame * kCubeTexels * sizeof(uint16_t)
                                                   options:MTLResourceStorageModeShared];
            _cubeFrameInstances[i] = [_device newBufferWithLength:kCubeBakeInstances * sizeof(InstanceData)
                                                          options:MTLResourceStorageModeShared];
        }
        _cubeInstances = [_device newBufferWithLength:kCubeBakeInstances * sizeof(InstanceData) options:MTLResourceStorageModeShared];
        _poolOwner.assign(kCubePoolSize, -1);
        _poolStamp.assign(kCubePoolSize, 0);
    }
    tPass.faces = 1;
    for (int blend = 0; blend < 3; ++blend) {
        _worldPipelines[blend] = [self pipelineWithLibrary:library
                                                      view:view
                                                    vertex:@"world_vertex"
                                                     blend:static_cast<Blend>(blend)];
        _objectPipelines[blend] = [self pipelineWithLibrary:library
                                                       view:view
                                                     vertex:@"object_vertex"
                                                      blend:static_cast<Blend>(blend)];
        if (!_worldPipelines[blend] || !_objectPipelines[blend]) {
            return NO;
        }
    }
    _pipelineCutout = false;
    _worldSolidPipeline = [self pipelineWithLibrary:library view:view vertex:@"world_vertex" blend:Blend::Opaque];
    _objectSolidPipeline = [self pipelineWithLibrary:library view:view vertex:@"object_vertex" blend:Blend::Opaque];
    _buildingPrepass = true;
    _prepassWorldPipeline = [self pipelineWithLibrary:library view:view vertex:@"world_vertex" blend:Blend::Opaque];
    _prepassObjectPipeline = [self pipelineWithLibrary:library view:view vertex:@"object_vertex" blend:Blend::Opaque];
    _buildingPrepass = false;
    if (!_prepassWorldPipeline || !_prepassObjectPipeline) _prepass = false;
    _pipelineCutout = true;
    if (!_worldSolidPipeline || !_objectSolidPipeline) return NO;
    if (_graphics.water && _graphics.water_reflections) {
        const NSUInteger samples = _sampleCount;
        const bool soft = _softParticles;
        const bool deferred = _deferred;
        _sampleCount = 1;
        _softParticles = false;
        _deferred = false;
        _pipelineClip = true;
        _reflectWorldPipeline = [self pipelineWithLibrary:library view:view vertex:@"world_vertex" blend:Blend::Opaque];
        _reflectObjectPipeline = [self pipelineWithLibrary:library view:view vertex:@"object_vertex" blend:Blend::Opaque];
        _reflectSkinnedPipeline = [self skinnedPipelineWithLibrary:library view:view blended:false];
        _pipelineClip = false;
        _sampleCount = samples;
        _softParticles = soft;
        _deferred = deferred;
    }

    if (_graphics.water) {
        _deepWaterPipeline = [self pipelineWithLibrary:library
                                                view:view
                                              vertex:@"world_vertex"
                                               blend:Blend::Opaque
                                            fragment:_softParticles ? @"water_deep_distance" : @"water_deep"];
        _deepFallPipeline = [self pipelineWithLibrary:library
                                               view:view
                                             vertex:@"world_vertex"
                                              blend:Blend::Opaque
                                           fragment:_softParticles ? @"waterfall_deep_distance" : @"waterfall_deep"];
        if (!_deepFallPipeline) _deepWaterPipeline = nil;
        if (_graphics.water_ripples) [self createWaveSimulation:library];
    }
    _skinnedPipeline = [self skinnedPipelineWithLibrary:library view:view blended:false];
    if (_graphics.shadows || _graphics.fire_shadows) {
        _buildingShadow = true;
        _shadowWorldPipeline = [self pipelineWithLibrary:library view:view vertex:@"world_shadow_vertex" blend:Blend::Opaque];
        _shadowObjectPipeline = [self pipelineWithLibrary:library view:view vertex:@"object_shadow_vertex" blend:Blend::Opaque];
        _buildingDepthOnly = true;
        _shadowSolidWorldPipeline = [self pipelineWithLibrary:library view:view vertex:@"world_shadow_vertex" blend:Blend::Opaque];
        _shadowSolidObjectPipeline = [self pipelineWithLibrary:library view:view vertex:@"object_shadow_vertex" blend:Blend::Opaque];
        _buildingDepthOnly = false;
        _shadowSkinnedPipeline = [self skinnedPipelineWithLibrary:library view:view blended:false];
        if (_deferred) {
            _buildingCube = true;
            _cubeWorldPipeline = [self pipelineWithLibrary:library view:view vertex:@"cube_world_vertex" blend:Blend::Opaque];
            _cubeObjectPipeline = [self pipelineWithLibrary:library view:view vertex:@"cube_object_vertex" blend:Blend::Opaque];
            _cubeSkinnedPipeline = [self skinnedPipelineWithLibrary:library view:view blended:false];
            _buildingCube = false;
        }
        _buildingShadow = false;
        _shadowSize = kShadowSize;
        MTLTextureDescriptor* map = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                      width:_shadowSize
                                                                                     height:_shadowSize
                                                                                  mipmapped:NO];
        map.textureType = MTLTextureType2DArray;
        map.arrayLength = 2;
        map.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        map.storageMode = MTLStorageModePrivate;
        if (_graphics.shadows) {
            _shadowMap = [_device newTextureWithDescriptor:map];
        }
        if (_graphics.fire_shadows) {
            MTLTextureDescriptor* cube = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                           width:kPointShadowSize
                                                                                          height:kPointShadowSize
                                                                                       mipmapped:NO];
            cube.textureType = MTLTextureType2DArray;
            cube.arrayLength = kPointSlots * 6;
            cube.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            cube.storageMode = MTLStorageModePrivate;
            _pointMap = [_device newTextureWithDescriptor:cube];
            _pointStatic = [_device newTextureWithDescriptor:cube];
            MTLTextureDescriptor* flames = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                             width:kFlameCubeSize
                                                                                            height:kFlameCubeSize
                                                                                         mipmapped:NO];
            flames.textureType = MTLTextureType2DArray;
            flames.arrayLength = kFlameCubes * 6;
            flames.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            flames.storageMode = MTLStorageModePrivate;
            _flameCubes = [_device newTextureWithDescriptor:flames];
            for (auto& buffer : _pointInstanceBuffers) {
                buffer = [_device newBufferWithLength:kPointInstanceCapacity * sizeof(InstanceData)
                                              options:MTLResourceStorageModeShared];
            }
        }
        MTLDepthStencilDescriptor* depth = [[MTLDepthStencilDescriptor alloc] init];
        depth.depthCompareFunction = MTLCompareFunctionLessEqual;
        depth.depthWriteEnabled = YES;
        _shadowDepth = [_device newDepthStencilStateWithDescriptor:depth];
        MTLSamplerDescriptor* compare = [[MTLSamplerDescriptor alloc] init];
        compare.minFilter = MTLSamplerMinMagFilterLinear;
        compare.magFilter = MTLSamplerMinMagFilterLinear;
        compare.sAddressMode = MTLSamplerAddressModeClampToEdge;
        compare.tAddressMode = MTLSamplerAddressModeClampToEdge;
        compare.compareFunction = MTLCompareFunctionLessEqual;
        _shadowSampler = [_device newSamplerStateWithDescriptor:compare];
        if (!_shadowWorldPipeline || !_shadowObjectPipeline || !_shadowSkinnedPipeline) {
            _shadowMap = nil;
            _pointMap = nil;
        }
        if (!_pointStatic || !_pointInstanceBuffers[0]) _pointMap = nil;
    }
    _skinnedFadePipeline = [self skinnedPipelineWithLibrary:library view:view blended:true];
    if (_upscale) {
        MTLRenderPipelineDescriptor* stretch = [[MTLRenderPipelineDescriptor alloc] init];
        stretch.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        stretch.fragmentFunction = [library newFunctionWithName:@"stretch_fragment"];
        stretch.colorAttachments[0].pixelFormat = view.colorPixelFormat;
        NSError* stretchError = nil;
        _stretchPipeline = [_device newRenderPipelineStateWithDescriptor:stretch error:&stretchError];
        if (!_stretchPipeline) NSLog(@"GothicPort: stretch pipeline failed: %@", stretchError);
    }
    if (!_hdr) {
        MTLRenderPipelineDescriptor* picture = [[MTLRenderPipelineDescriptor alloc] init];
        picture.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        picture.fragmentFunction = [library newFunctionWithName:@"picture_fragment"];
        picture.colorAttachments[0].pixelFormat = view.colorPixelFormat;
        NSError* pictureError = nil;
        _picturePipeline = [_device newRenderPipelineStateWithDescriptor:picture error:&pictureError];
        if (!_picturePipeline) NSLog(@"GothicPort: picture pipeline failed: %@", pictureError);
    }
    if (_temporal) {
        MTLRenderPipelineDescriptor* motion = [[MTLRenderPipelineDescriptor alloc] init];
        motion.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        motion.fragmentFunction = [library newFunctionWithName:@"motion_fragment"];
        motion.colorAttachments[0].pixelFormat = MTLPixelFormatRG16Float;
        NSError* error = nil;
        _motionPipeline = [_device newRenderPipelineStateWithDescriptor:motion error:&error];
        MTLRenderPipelineDescriptor* actorMotion = [[MTLRenderPipelineDescriptor alloc] init];
        actorMotion.vertexFunction = [library newFunctionWithName:@"actor_motion_vertex"];
        actorMotion.fragmentFunction = [library newFunctionWithName:@"actor_motion_fragment"];
        actorMotion.vertexDescriptor = skinned_vertex_descriptor();
        actorMotion.colorAttachments[0].pixelFormat = MTLPixelFormatRG16Float;
        actorMotion.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        _actorMotionPipeline = [_device newRenderPipelineStateWithDescriptor:actorMotion error:&error];
        MTLRenderPipelineDescriptor* sharpen = [[MTLRenderPipelineDescriptor alloc] init];
        sharpen.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        sharpen.fragmentFunction = [library newFunctionWithName:@"sharpen_fragment"];
        sharpen.colorAttachments[0].pixelFormat = view.colorPixelFormat;
        _sharpenPipeline = [_device newRenderPipelineStateWithDescriptor:sharpen error:&error];
        MTLDepthStencilDescriptor* depth = [[MTLDepthStencilDescriptor alloc] init];
        depth.depthCompareFunction = MTLCompareFunctionGreaterEqual;
        depth.depthWriteEnabled = NO;
        _motionDepth = [_device newDepthStencilStateWithDescriptor:depth];
        if (!_motionPipeline || !_actorMotionPipeline || !_sharpenPipeline) {
            NSLog(@"GothicPort: motion pipelines failed: %@", error);
            _temporal = false;
        }
    }
    if (_upscale && !_temporal && !_stretchPipeline) _upscale = false;
    NSLog(@"GothicPort: upscale %s, render scale %.2f", !_upscale ? "off" : _temporal ? "MetalFX temporal" : "bilinear stretch",
          _graphics.render_scale);
    if (!_skinnedPipeline || !_skinnedFadePipeline) {
        return NO;
    }
    MTLRenderPipelineDescriptor* sky = [[MTLRenderPipelineDescriptor alloc] init];
    sky.rasterSampleCount = _sampleCount;
    sky.vertexFunction = [library newFunctionWithName:@"sky_vertex"];
    sky.fragmentFunction = [library newFunctionWithName:@"sky_fragment"];
    sky.colorAttachments[0].pixelFormat = _sceneColorFormat;
    sky.colorAttachments[0].writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
    sky.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    [self addDistanceAttachment:sky write:false];
    NSError* skyError = nil;
    _skyPipeline = [_device newRenderPipelineStateWithDescriptor:sky error:&skyError];
    if (!_skyPipeline) {
        NSLog(@"GothicPort: sky pipeline creation failed: %@", skyError);
        return NO;
    }
    {
        MTLRenderPipelineDescriptor* blend = [[MTLRenderPipelineDescriptor alloc] init];
        blend.rasterSampleCount = _sampleCount;
        blend.vertexFunction = [library newFunctionWithName:@"screen_blend_vertex"];
        blend.fragmentFunction = [library newFunctionWithName:@"screen_blend_fragment"];
        blend.colorAttachments[0].pixelFormat = _sceneColorFormat;
        blend.colorAttachments[0].writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        blend.colorAttachments[0].blendingEnabled = YES;
        blend.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        blend.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        blend.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        [self addDistanceAttachment:blend write:false];
        _screenBlendAlpha = [_device newRenderPipelineStateWithDescriptor:blend error:nil];
        blend.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
        _screenBlendAdd = [_device newRenderPipelineStateWithDescriptor:blend error:nil];
    }
    sky.vertexFunction = [library newFunctionWithName:@"planet_vertex"];
    sky.fragmentFunction = [library newFunctionWithName:@"planet_fragment"];
    sky.colorAttachments[0].blendingEnabled = YES;
    sky.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
    sky.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
    sky.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
    sky.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
    _planetPipeline = [_device newRenderPipelineStateWithDescriptor:sky error:&skyError];
    MTLVertexDescriptor* domeVertex = [MTLVertexDescriptor vertexDescriptor];
    domeVertex.attributes[0].format = MTLVertexFormatFloat3;
    domeVertex.attributes[0].offset = offsetof(gp::SkyDomeVertex, position);
    domeVertex.attributes[1].format = MTLVertexFormatFloat2;
    domeVertex.attributes[1].offset = offsetof(gp::SkyDomeVertex, uv);
    domeVertex.attributes[2].format = MTLVertexFormatFloat;
    domeVertex.attributes[2].offset = offsetof(gp::SkyDomeVertex, height);
    domeVertex.layouts[0].stride = sizeof(gp::SkyDomeVertex);
    for (int additive = 0; additive < 2; ++additive) {
        MTLRenderPipelineDescriptor* dome = [[MTLRenderPipelineDescriptor alloc] init];
        dome.rasterSampleCount = _sampleCount;
        dome.vertexFunction = [library newFunctionWithName:@"dome_vertex"];
        dome.fragmentFunction = [library newFunctionWithName:@"dome_fragment"];
        dome.vertexDescriptor = domeVertex;
        dome.colorAttachments[0].pixelFormat = _sceneColorFormat;
        dome.colorAttachments[0].writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        dome.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        [self addDistanceAttachment:dome write:false];
        MTLRenderPipelineColorAttachmentDescriptor* color = dome.colorAttachments[0];
        color.blendingEnabled = YES;
        color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        color.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
        color.destinationRGBBlendFactor = additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
        color.destinationAlphaBlendFactor = additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
        _domePipelines[additive] = [_device newRenderPipelineStateWithDescriptor:dome error:&skyError];
    }
    MTLVertexDescriptor* barrierVertex = [MTLVertexDescriptor vertexDescriptor];
    barrierVertex.attributes[0].format = MTLVertexFormatFloat3;
    barrierVertex.attributes[0].offset = offsetof(gp::BarrierVertex, position);
    barrierVertex.attributes[1].format = MTLVertexFormatFloat2;
    barrierVertex.attributes[1].offset = offsetof(gp::BarrierVertex, uv);
    barrierVertex.attributes[2].format = MTLVertexFormatFloat;
    barrierVertex.attributes[2].offset = offsetof(gp::BarrierVertex, alpha);
    barrierVertex.layouts[0].stride = sizeof(gp::BarrierVertex);
    MTLRenderPipelineDescriptor* barrier = [[MTLRenderPipelineDescriptor alloc] init];
    barrier.rasterSampleCount = _sampleCount;
    barrier.vertexFunction = [library newFunctionWithName:@"barrier_vertex"];
    barrier.fragmentFunction = [library newFunctionWithName:@"barrier_fragment"];
    barrier.vertexDescriptor = barrierVertex;
    barrier.colorAttachments[0].pixelFormat = _sceneColorFormat;
    barrier.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    [self addDistanceAttachment:barrier write:false];
    barrier.colorAttachments[0].blendingEnabled = YES;
    barrier.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    barrier.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
    barrier.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
    barrier.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
    _barrierPipeline = [_device newRenderPipelineStateWithDescriptor:barrier error:&skyError];
    if (!_planetPipeline || !_domePipelines[0] || !_domePipelines[1] || !_barrierPipeline) {
        NSLog(@"GothicPort: sky dome pipeline creation failed: %@", skyError);
        return NO;
    }
    if (_graphics.enhanced_sky) [self makeAtmosphere:library];
    for (int blend = 0; blend < 3; ++blend) {
        _spritePipelines[blend] = [self spritePipelineWithLibrary:library view:view blend:blend];
        if (!_spritePipelines[blend]) {
            return NO;
        }
    }
    if (_hdr && ![self makePostPipelines:library view:view]) {
        return NO;
    }
    {
        MTLRenderPipelineDescriptor* portal = [[MTLRenderPipelineDescriptor alloc] init];
        portal.rasterSampleCount = _sampleCount;
        portal.vertexFunction = [library newFunctionWithName:@"portal_vertex"];
        portal.fragmentFunction = [library newFunctionWithName:@"portal_fragment"];
        portal.colorAttachments[0].pixelFormat = _sceneColorFormat;
        portal.colorAttachments[0].blendingEnabled = YES;
        portal.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        portal.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        portal.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
        portal.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        portal.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        [self addDistanceAttachment:portal write:false];
        NSError* portalError = nil;
        _portalPipeline = [_device newRenderPipelineStateWithDescriptor:portal error:&portalError];
        if (!_portalPipeline) NSLog(@"GothicPort: portal pipeline failed: %@", portalError);
    }
    MTLSamplerDescriptor* sampler = [[MTLSamplerDescriptor alloc] init];
    sampler.minFilter = MTLSamplerMinMagFilterLinear;
    sampler.magFilter = MTLSamplerMinMagFilterLinear;
    sampler.mipFilter = MTLSamplerMipFilterLinear;
    sampler.sAddressMode = MTLSamplerAddressModeRepeat;
    sampler.tAddressMode = MTLSamplerAddressModeRepeat;
    sampler.maxAnisotropy = _graphics.anisotropic ? 16 : 1;
    _albedoSampler = [_device newSamplerStateWithDescriptor:sampler];
    for (auto& slot : _pointSlots) slot = PointSlot{};
    for (auto& slot : _flameSlots) slot = {};
    return YES;
}

- (nullable id<MTLRenderPipelineState>)pipelineWithLibrary:(id<MTLLibrary>)library
                                                      view:(MTKView*)view
                                                    vertex:(NSString*)vertexFunction
                                                     blend:(Blend)blend {
    return [self pipelineWithLibrary:library view:view vertex:vertexFunction blend:blend fragment:nil];
}

- (nullable id<MTLRenderPipelineState>)pipelineWithLibrary:(id<MTLLibrary>)library
                                                      view:(MTKView*)view
                                                    vertex:(NSString*)vertexFunction
                                                     blend:(Blend)blend
                                                  fragment:(nullable NSString*)fragmentFunction {
    MTLVertexDescriptor* vertex = [MTLVertexDescriptor vertexDescriptor];
    vertex.attributes[0].format = MTLVertexFormatFloat3;
    vertex.attributes[0].offset = offsetof(gp::GeometryVertex, position);
    vertex.attributes[1].format = MTLVertexFormatFloat2;
    vertex.attributes[1].offset = offsetof(gp::GeometryVertex, uv);
    vertex.attributes[2].format = MTLVertexFormatUChar4Normalized_BGRA;
    vertex.attributes[2].offset = offsetof(gp::GeometryVertex, color);
    vertex.attributes[3].format = MTLVertexFormatUShort2Normalized;
    vertex.attributes[3].offset = offsetof(gp::GeometryVertex, lightmap_uv);
    vertex.attributes[4].format = MTLVertexFormatUShort;
    vertex.attributes[4].offset = offsetof(gp::GeometryVertex, lightmap_layer);
    vertex.attributes[5].format = MTLVertexFormatUShort;
    vertex.attributes[5].offset = offsetof(gp::GeometryVertex, reserved);
    vertex.attributes[6].format = MTLVertexFormatInt1010102Normalized;
    vertex.attributes[6].offset = offsetof(gp::GeometryVertex, normal);
    vertex.attributes[7].format = MTLVertexFormatFloat2;
    vertex.attributes[7].offset = offsetof(gp::GeometryVertex, uv2);
    vertex.attributes[8].format = MTLVertexFormatUChar4Normalized_BGRA;
    vertex.attributes[8].offset = offsetof(gp::GeometryVertex, sunlit);
    vertex.layouts[0].stride = sizeof(gp::GeometryVertex);

    MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.rasterSampleCount = _sampleCount;
    descriptor.vertexFunction = [library newFunctionWithName:vertexFunction];
    descriptor.fragmentFunction = [self sceneFunction:library
                                                 name:fragmentFunction ?: (_deferred && blend == Blend::Opaque ? @"scene_fragment_gbuffer"
                                                                           : _softParticles && blend == Blend::Opaque
                                                                               ? @"scene_fragment_distance"
                                                                               : @"scene_fragment")];
    descriptor.vertexDescriptor = vertex;
    descriptor.colorAttachments[0].pixelFormat = _sceneColorFormat;
    descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    if (_buildingShadow) {
        descriptor.depthAttachmentPixelFormat = kShadowFormat;
        descriptor.rasterSampleCount = 1;
        descriptor.fragmentFunction = _buildingDepthOnly ? nil : [library newFunctionWithName:_buildingCube ? @"cube_caster_fragment" : @"shadow_fragment"];
        descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatInvalid;
        if (_buildingCube) descriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
        NSError* error = nil;
        id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pipeline) NSLog(@"GothicPort: shadow pipeline failed: %@", error);
        return pipeline;
    }
    if (_buildingPrepass) {
        descriptor.fragmentFunction = nil;
        descriptor.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
        [self addDistanceAttachment:descriptor write:false];
        NSError* error = nil;
        id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pipeline) NSLog(@"GothicPort: prepass pipeline failed: %@", error);
        return pipeline;
    }
    [self addDistanceAttachment:descriptor write:blend == Blend::Opaque];
    descriptor.alphaToCoverageEnabled = blend == Blend::Opaque && _sampleCount > 1;
    descriptor.alphaToOneEnabled = descriptor.alphaToCoverageEnabled;
    if (blend != Blend::Opaque) {
        MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
        color.blendingEnabled = YES;
        color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        color.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
        color.destinationRGBBlendFactor =
            blend == Blend::Additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
        color.destinationAlphaBlendFactor =
            blend == Blend::Additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
    }

    if ([fragmentFunction hasPrefix:@"water_transmit"]) {
        MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
        color.sourceRGBBlendFactor = MTLBlendFactorZero;
        color.destinationRGBBlendFactor = MTLBlendFactorSourceColor;
        color.sourceAlphaBlendFactor = MTLBlendFactorZero;
        color.destinationAlphaBlendFactor = MTLBlendFactorOne;
    } else if ([fragmentFunction hasPrefix:@"water_emit"]) {
        MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
        color.sourceRGBBlendFactor = MTLBlendFactorOne;
        color.destinationRGBBlendFactor = MTLBlendFactorOne;
        color.sourceAlphaBlendFactor = MTLBlendFactorOne;
        color.destinationAlphaBlendFactor = MTLBlendFactorZero;
    }
    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline) {
        NSLog(@"GothicPort: pipeline creation failed: %@", error);
    }
    return pipeline;
}

- (nullable id<MTLRenderPipelineState>)skinnedPipelineWithLibrary:(id<MTLLibrary>)library
                                                             view:(MTKView*)view
                                                          blended:(bool)blended {
    MTLVertexDescriptor* vertex = skinned_vertex_descriptor();
    MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.rasterSampleCount = _sampleCount;
    descriptor.vertexFunction = [library newFunctionWithName:@"skinned_vertex"];
    descriptor.alphaToCoverageEnabled = !blended && _sampleCount > 1;
    descriptor.alphaToOneEnabled = descriptor.alphaToCoverageEnabled;
    descriptor.fragmentFunction =
        [self sceneFunction:library
                       name:_deferred && !blended ? @"scene_fragment_gbuffer"
                            : _softParticles && !blended ? @"scene_fragment_distance"
                                                         : @"scene_fragment"];
    descriptor.vertexDescriptor = vertex;
    descriptor.colorAttachments[0].pixelFormat = _sceneColorFormat;
    descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    if (_buildingShadow) {
        descriptor.depthAttachmentPixelFormat = kShadowFormat;
        descriptor.rasterSampleCount = 1;
        descriptor.alphaToCoverageEnabled = NO;
        descriptor.alphaToOneEnabled = NO;
        descriptor.vertexFunction = [library newFunctionWithName:_buildingCube ? @"cube_skinned_vertex" : @"skinned_shadow_vertex"];
        descriptor.fragmentFunction = [library newFunctionWithName:_buildingCube ? @"cube_caster_fragment" : @"shadow_fragment"];
        if (_buildingCube) descriptor.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
        descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatInvalid;
        NSError* error = nil;
        id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pipeline) NSLog(@"GothicPort: shadow skinned pipeline failed: %@", error);
        return pipeline;
    }
    [self addDistanceAttachment:descriptor write:!blended];
    if (blended) {
        MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
        color.blendingEnabled = YES;
        color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        color.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
        color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline) {
        NSLog(@"GothicPort: skinned pipeline creation failed: %@", error);
    }
    return pipeline;
}

- (nullable id<MTLRenderPipelineState>)spritePipelineWithLibrary:(id<MTLLibrary>)library
                                                            view:(MTKView*)view
                                                           blend:(int)blend {
    MTLVertexDescriptor* vertex = [MTLVertexDescriptor vertexDescriptor];
    vertex.attributes[0].format = MTLVertexFormatFloat3;
    vertex.attributes[0].offset = offsetof(SpriteVertex, position);
    vertex.attributes[1].format = MTLVertexFormatFloat2;
    vertex.attributes[1].offset = offsetof(SpriteVertex, uv);
    vertex.attributes[2].format = MTLVertexFormatUChar4Normalized;
    vertex.attributes[2].offset = offsetof(SpriteVertex, color);
    vertex.attributes[3].format = MTLVertexFormatFloat;
    vertex.attributes[3].offset = offsetof(SpriteVertex, soft);
    vertex.attributes[4].format = MTLVertexFormatFloat;
    vertex.attributes[4].offset = offsetof(SpriteVertex, frame_mix);
    vertex.layouts[0].stride = sizeof(SpriteVertex);

    MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.rasterSampleCount = _sampleCount;
    descriptor.vertexFunction = [library newFunctionWithName:@"sprite_vertex"];
    NSString* fragment = @"sprite_fragment";
    if (static_cast<gp::SpriteBlend>(blend) == gp::SpriteBlend::Add) fragment = @"sprite_fragment_additive";
    if (static_cast<gp::SpriteBlend>(blend) == gp::SpriteBlend::Multiply) fragment = @"sprite_fragment_unfogged";
    if (_softParticles) fragment = [fragment stringByAppendingString:@"_soft"];
    descriptor.fragmentFunction = [library newFunctionWithName:fragment];
    descriptor.vertexDescriptor = vertex;
    descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    [self addDistanceAttachment:descriptor write:false];
    MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
    color.pixelFormat = _sceneColorFormat;
    color.blendingEnabled = YES;
    switch (static_cast<gp::SpriteBlend>(blend)) {
        case gp::SpriteBlend::Add:
            color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            color.destinationRGBBlendFactor = MTLBlendFactorOne;
            break;
        case gp::SpriteBlend::Multiply:
            color.sourceRGBBlendFactor = MTLBlendFactorDestinationColor;
            color.destinationRGBBlendFactor = MTLBlendFactorZero;
            break;
        default:
            color.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            break;
    }
    color.sourceAlphaBlendFactor = MTLBlendFactorZero;
    color.destinationAlphaBlendFactor = MTLBlendFactorOne;
    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline) {
        NSLog(@"GothicPort: sprite pipeline creation failed: %@", error);
    }
    return pipeline;
}

- (void)makeAtmosphere:(id<MTLLibrary>)library {
    auto make = [&](NSString* fragment, MTLPixelFormat format) -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
        descriptor.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        descriptor.fragmentFunction = [library newFunctionWithName:fragment];
        descriptor.colorAttachments[0].pixelFormat = format;
        NSError* error = nil;
        id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pipeline) NSLog(@"GothicPort: atmosphere pipeline %@ failed: %@", fragment, error);
        return pipeline;
    };
    const MTLPixelFormat wide = _device.supports32BitFloatFiltering ? MTLPixelFormatRGBA32Float : MTLPixelFormatRGBA16Float;
    _atmTransmittancePipeline = make(@"atm_transmittance_lut", MTLPixelFormatRGBA16Float);
    _atmMultiPipeline = make(@"atm_multiscatter_lut", MTLPixelFormatRGBA16Float);
    _atmViewPipeline = make(@"atm_sky_view_lut", wide);
    _atmReferencePipeline = make(@"atm_reference", wide);
    _atmSkyPipeline = make(@"atm_sky_color", MTLPixelFormatRGBA16Float);
    _atmSky = [self renderTarget:MTLPixelFormatRGBA16Float width:192 height:160 samples:1 memoryless:false];
    _atmTransmittance = [self renderTarget:MTLPixelFormatRGBA16Float width:256 height:64 samples:1 memoryless:false];
    _atmMulti = [self renderTarget:MTLPixelFormatRGBA16Float width:32 height:32 samples:1 memoryless:false];
    _atmView = [self renderTarget:wide width:192 height:108 samples:1 memoryless:false];
    _atmReference = [self renderTarget:wide width:2 height:1 samples:1 memoryless:false];
    _atmStatic = false;
    _atmStep = 0;
    if (!_atmTransmittancePipeline || !_atmMultiPipeline || !_atmViewPipeline || !_atmReferencePipeline ||
        !_atmSkyPipeline || !_atmTransmittance || !_atmMulti || !_atmView || !_atmReference || !_atmSky) {
        _atmViewPipeline = nil;
    }
}

- (void)updateWeather:(float)dt now:(double)now {
    float minutes = 0;
    if (_weatherClock >= 0) {
        minutes = _clockMinutes - _weatherClock;
        if (minutes < -720.0f) minutes += 1440.0f;
    }
    _weatherClock = _clockMinutes;
    const float rain = std::clamp(_rainWeight, 0.0f, 1.0f);
    const float daylight = smooth_step(-0.05f, 0.3f, _skyFrame.sun_direction.y) * std::clamp(_skyFrame.sun_alpha, 0.0f, 1.0f);
    _wet.update(minutes, rain, daylight);
    if (_wetOverride >= 0) {
        _wet.ground = _wetOverride;
        _wet.puddles = _wetOverride;
    }
    _flash = 0;
    if (!_graphics.lightning || _underwater || rain < kLightningRain) {
        _bolt.clear();
        _lightningNext = -1;
        return;
    }
    auto random = [&]() {
        _lightningSeed = _lightningSeed * 1664525u + 1013904223u;
        return float(_lightningSeed >> 8) / float(1u << 24);
    };
    if (_lightningInterval > 0) {
        const double strike = std::floor(now / _lightningInterval) * _lightningInterval;
        if (strike > _lightningStart + 1e-3) {
            _lightningStart = strike;
            [self makeBolt:random];
        }
    } else {
        const bool storm = _rainSchedule.window().lightning;
        if (_lightningNext < 0) _lightningNext = now + (storm ? 4.0 : 15.0) + random() * (storm ? 10.0 : 40.0);
        if (now >= _lightningNext) {
            _lightningStart = now;
            _lightningNext = now + (storm ? 6.0 : 25.0) + random() * (storm ? 12.0 : 45.0);
            [self makeBolt:random];
        }
    }
    const float t = float(now - _lightningStart);
    float envelope = 0;
    if (t >= 0 && t < 0.07f) {
        envelope = 1.0f;
    } else if (t < 0.14f) {
        envelope = 0.25f;
    } else if (t < 0.2f) {
        envelope = 0.85f;
    } else if (t < 0.7f) {
        envelope = 0.85f * std::exp(-(t - 0.2f) / 0.08f);
    }
    _flash = envelope * std::clamp((rain - kLightningRain) / (1.0f - kLightningRain) * 0.6f + 0.4f, 0.0f, 1.0f);
}

- (void)makeBolt:(const std::function<float()>&)random {
    const simd_float3 forward = simd_normalize([self forward]);
    const float azimuth = std::atan2(forward.z, forward.x) + (random() - 0.5f) * 1.4f;
    auto direction = [](float a, float e) {
        return simd_make_float4(std::cos(e) * std::cos(a), std::sin(e), std::cos(e) * std::sin(a), 1.0f);
    };
    std::vector<simd_float2> path = {simd_make_float2(azimuth, 0.32f + random() * 0.1f),
                                      simd_make_float2(azimuth + (random() - 0.5f) * 0.12f, -0.02f)};
    for (int level = 0; level < 3; ++level) {
        std::vector<simd_float2> finer;
        const float jitter = 0.07f * std::pow(0.5f, float(level));
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            finer.push_back(path[i]);
            simd_float2 middle = (path[i] + path[i + 1]) * 0.5f;
            middle.x += (random() - 0.5f) * jitter;
            middle.y += (random() - 0.5f) * jitter * 0.3f;
            finer.push_back(middle);
        }
        finer.push_back(path.back());
        path = finer;
    }
    _bolt.clear();
    for (const simd_float2& p : path) _bolt.push_back(direction(p.x, p.y));
    _bolt.front().w = 0;
    const int from = 2 + int(random() * 3.0f);
    simd_float2 p = path[size_t(from)];
    const float side = random() < 0.5f ? -1.0f : 1.0f;
    simd_float4 start = direction(p.x, p.y);
    start.w = 0;
    _bolt.push_back(start);
    for (int i = 0; i < 2; ++i) {
        p += simd_make_float2(side * (0.02f + random() * 0.025f), -(0.025f + random() * 0.03f));
        _bolt.push_back(direction(p.x, p.y));
    }
}

- (id<MTLFunction>)sceneFunction:(id<MTLLibrary>)library name:(NSString*)name {
    if (![name hasPrefix:@"scene_fragment"]) return [library newFunctionWithName:name];
    MTLFunctionConstantValues* values = [[MTLFunctionConstantValues alloc] init];
    bool cutout = _pipelineCutout;
    bool clip = _pipelineClip;
    [values setConstantValue:&cutout type:MTLDataTypeBool atIndex:0];
    [values setConstantValue:&clip type:MTLDataTypeBool atIndex:1];
    bool deferred = [name isEqualToString:@"scene_fragment_gbuffer"];
    [values setConstantValue:&deferred type:MTLDataTypeBool atIndex:2];
    NSError* error = nil;
    id<MTLFunction> function = [library newFunctionWithName:name constantValues:values error:&error];
    if (!function) NSLog(@"GothicPort: %@ specialization failed: %@", name, error);
    return function;
}

- (bool)cutoutMaterial:(uint32_t)material {
    const MaterialState& state = _materials[material];
    auto cut = [&](uint32_t slot) { return slot < _textureCutout.size() ? _textureCutout[slot] != 0 : slot != UINT32_MAX; };
    if (cut(state.texture)) return true;
    for (uint32_t frame : state.frames) {
        if (cut(frame)) return true;
    }
    return false;
}

- (id<MTLRenderCommandEncoder>)encoder:(id<MTLCommandBuffer>)commands pass:(MTLRenderPassDescriptor*)pass name:(const char*)name {
    if (_profiler) {
        [_profiler attach:pass name:name];
        [_profiler pass:name drawnTriangles:_drawnTriangles draws:_drawCalls];
    }
    return [commands renderCommandEncoderWithDescriptor:pass];
}

- (bool)tonedSky {
    return _graphics.toned_sky && !(_effectOff & (1u << kEffectSky));
}

- (bool)skyOn {
    return _graphics.enhanced_sky && _domeReady && _atmViewPipeline != nil && ![self tonedSky];
}

- (void)encodeAtmosphere:(id<MTLCommandBuffer>)commands frame:(const FrameUniforms&)frame {
    if (![self skyOn]) return;
    auto pass = [&](id<MTLTexture> target) {
        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = target;
        descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        return [self encoder:commands pass:descriptor name:"sky tables"];
    };
    if (!_atmStatic) {
        id<MTLRenderCommandEncoder> encoder = pass(_atmTransmittance);
        [encoder setRenderPipelineState:_atmTransmittancePipeline];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        encoder = pass(_atmMulti);
        [encoder setRenderPipelineState:_atmMultiPipeline];
        [encoder setFragmentTexture:_atmTransmittance atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        _atmStatic = true;
        _atmStep = 0;
    }
    const uint32_t step = _atmStep < 3 ? _atmStep : _atmStep % 3;
    ++_atmStep;
    const simd_float3 sun = simd_normalize(to_simd(_skyFrame.sun_direction));
    const simd_float3 moon = simd_normalize(to_simd(_skyFrame.moon_direction));
    const float sunAzimuth = std::atan2(sun.z, sun.x);
    const float moonAzimuth = std::atan2(moon.z, moon.x) - sunAzimuth;
    const float moonFlat = std::sqrt(std::max(0.0f, 1.0f - moon.y * moon.y));
    AtmosphereLights lights;
    lights.sun = simd_make_float4(std::sqrt(std::max(0.0f, 1.0f - sun.y * sun.y)), sun.y, 0, sun.y > -0.35f ? 1.0f : 0.0f);
    lights.moon = simd_make_float4(std::cos(moonAzimuth) * moonFlat, moon.y, std::sin(moonAzimuth) * moonFlat,
                                   moon.y > -0.2f ? kSkyMoonLight * std::clamp(_skyFrame.moon_alpha, 0.0f, 1.0f) : 0.0f);
    const bool all = _atmStep <= 3;
    if (all || step == 0) {
        id<MTLRenderCommandEncoder> encoder = pass(_atmView);
        [encoder setRenderPipelineState:_atmViewPipeline];
        [encoder setFragmentTexture:_atmTransmittance atIndex:0];
        [encoder setFragmentTexture:_atmMulti atIndex:1];
        [encoder setFragmentBytes:&lights length:sizeof(lights) atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
    if (all || step == 1) {
        id<MTLRenderCommandEncoder> encoder = pass(_atmReference);
        [encoder setRenderPipelineState:_atmReferencePipeline];
        [encoder setFragmentTexture:_atmView atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
    if (all || step == 2) {
        const SkyComposite composite{frame.sky_params, frame.sky_low, frame.sky_high, frame.fog_color};
        id<MTLRenderCommandEncoder> encoder = pass(_atmSky);
        [encoder setRenderPipelineState:_atmSkyPipeline];
        [encoder setFragmentTexture:_atmView atIndex:0];
        [encoder setFragmentTexture:_atmReference atIndex:1];
        [encoder setFragmentBytes:&composite length:sizeof(composite) atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
}

- (void)bindAtmosphere:(id<MTLRenderCommandEncoder>)encoder {
    const bool on = [self skyOn];
    [encoder setFragmentTexture:on ? _atmSky : _black atIndex:14];
    id<MTLTexture> milky = _milkyWaySlot < _textures.size() ? _textures[_milkyWaySlot] : nil;
    [encoder setFragmentTexture:milky ?: _black atIndex:16];
    id<MTLTexture> dust = _starDustSlot < _textures.size() ? _textures[_starDustSlot] : nil;
    [encoder setFragmentTexture:dust ?: _black atIndex:17];
    [encoder setVertexTexture:on ? _atmTransmittance : _black atIndex:0];
    [encoder setFragmentTexture:_roofMap ?: _black atIndex:18];
    id<MTLTexture> grain = _grainSlot < _textures.size() ? _textures[_grainSlot] : nil;
    [encoder setFragmentTexture:grain ?: _white atIndex:19];
    [encoder setVertexSamplerState:_postSampler atIndex:0];
    [encoder setFragmentSamplerState:_postSampler atIndex:3];
}

- (BOOL)makePostPipelines:(id<MTLLibrary>)library view:(MTKView*)view {
    auto make = [&](NSString* fragment, MTLPixelFormat format, bool additive) -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
        descriptor.vertexFunction = [library newFunctionWithName:@"post_vertex"];
        descriptor.fragmentFunction = [library newFunctionWithName:fragment];
        descriptor.colorAttachments[0].pixelFormat = format;
        if ([fragment isEqualToString:@"bloom_prefilter"]) descriptor.colorAttachments[1].pixelFormat = MTLPixelFormatR8Unorm;
        if (additive) {
            MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
            color.blendingEnabled = YES;
            color.sourceRGBBlendFactor = MTLBlendFactorOne;
            color.destinationRGBBlendFactor = MTLBlendFactorOne;
            color.sourceAlphaBlendFactor = MTLBlendFactorOne;
            color.destinationAlphaBlendFactor = MTLBlendFactorOne;
        }
        NSError* error = nil;
        id<MTLRenderPipelineState> pipeline = [_device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pipeline) NSLog(@"GothicPort: post pipeline %@ failed: %@", fragment, error);
        return pipeline;
    };
    _bloomPrefilter = make(@"bloom_prefilter", MTLPixelFormatRG11B10Float, false);
    _bloomDown = make(@"bloom_down", MTLPixelFormatRG11B10Float, false);
    _bloomUp = make(@"bloom_up", MTLPixelFormatRG11B10Float, true);
    _tonemap = make(@"tonemap_fragment", view.colorPixelFormat, false);
    _shaftsPipeline = make(@"shafts_fragment", MTLPixelFormatRG11B10Float, false);
    _godMaskPipeline = make(@"god_ray_mask_fragment", MTLPixelFormatRGBA16Float, false);
    _godZoomPipeline = make(@"god_ray_zoom_fragment", MTLPixelFormatRG11B10Float, false);
    if (_graphics.distance_blur) {
        _farPrefilter = make(@"far_prefilter", MTLPixelFormatRGBA16Float, false);
        _farDown = make(@"far_down", MTLPixelFormatRGBA16Float, false);
    }
    if (_graphics.occlusion_culling) {
        _hizPipeline = make(@"hiz_fragment", MTLPixelFormatR16Float, false);
        MTLTextureDescriptor* hiz = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                                                                       width:kHizWidth
                                                                                      height:kHizHeight
                                                                                   mipmapped:NO];
        hiz.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        hiz.storageMode = MTLStorageModeShared;
        for (auto& texture : _hiz) texture = [_device newTextureWithDescriptor:hiz];
        _hizDepth.assign(size_t(kHizWidth) * kHizHeight, 0.0f);
    }
    if (_graphics.ssao && [_device supportsFamily:MTLGPUFamilyApple3]) {
        _ssaoPipeline = make(@"ssao_fragment", MTLPixelFormatR8Unorm, false);
        _ssaoBlurPipeline = make(@"ssao_blur", MTLPixelFormatR8Unorm, false);
    }
    return _bloomPrefilter && _bloomDown && _bloomUp && _tonemap && _shaftsPipeline;
}

- (id<MTLTexture>)renderTarget:(MTLPixelFormat)format
                         width:(NSUInteger)width
                        height:(NSUInteger)height
                       samples:(NSUInteger)samples
                    memoryless:(bool)memoryless {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:width
                                                                                         height:height
                                                                                      mipmapped:NO];
    descriptor.textureType = samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
    descriptor.sampleCount = samples;
    descriptor.usage = MTLTextureUsageRenderTarget | (memoryless ? 0 : MTLTextureUsageShaderRead);
    descriptor.storageMode = memoryless ? MTLStorageModeMemoryless : MTLStorageModePrivate;
    id<MTLTexture> texture = [_device newTextureWithDescriptor:descriptor];
    if (!texture && memoryless) {
        descriptor.storageMode = MTLStorageModePrivate;
        texture = [_device newTextureWithDescriptor:descriptor];
    }
    return texture;
}

- (MTLRenderPassDescriptor*)hdrPassWithSize:(CGSize)size clearColor:(MTLClearColor)clearColor {
    const NSUInteger width = NSUInteger(size.width);
    const NSUInteger height = NSUInteger(size.height);
    if (width == 0 || height == 0) return nil;
    if (!_hdrColor || _hdrColor.width != width || _hdrColor.height != height) {
        _hdrColor = [self renderTarget:MTLPixelFormatRGBA16Float width:width height:height samples:1 memoryless:false];
        const bool water = _deepWaterPipeline != nil;
        _hdrMultisample = _sampleCount > 1 ? [self renderTarget:MTLPixelFormatRGBA16Float
                                                          width:width
                                                         height:height
                                                        samples:_sampleCount
                                                     memoryless:!water]
                                           : nil;
        const bool ssao = _ssaoPipeline && _ssaoBlurPipeline;
        const bool blur = _farPrefilter && _farDown;
        const bool depth = ssao || blur || _temporal || water || _graphics.light_shafts;
        _hdrDepth = [self renderTarget:MTLPixelFormatDepth32Float
                                 width:width
                                height:height
                               samples:_sampleCount
                            memoryless:!((depth && _sampleCount == 1) || water)];
        _waterScene = water ? [self renderTarget:MTLPixelFormatRGBA16Float width:width height:height samples:1 memoryless:false] : nil;
        _waterDepth = water ? [self renderTarget:MTLPixelFormatDepth32Float width:width height:height samples:1 memoryless:false] : nil;
        _depthResolved = depth && _sampleCount > 1
                             ? [self renderTarget:MTLPixelFormatDepth32Float width:width height:height samples:1 memoryless:false]
                             : (depth ? _hdrDepth : nil);
        _motion = _temporal ? [self renderTarget:MTLPixelFormatRG16Float width:width height:height samples:1 memoryless:false] : nil;
        _ldr = _upscale ? [self renderTarget:MTLPixelFormatBGRA8Unorm width:width height:height samples:1 memoryless:false] : nil;
#if !TARGET_OS_SIMULATOR
        _scaler = nil;
#endif
        _farHalf = blur ? [self renderTarget:MTLPixelFormatRGBA16Float
                                       width:std::max<NSUInteger>(1, width / 2)
                                      height:std::max<NSUInteger>(1, height / 2)
                                     samples:1
                                  memoryless:false]
                        : nil;
        _farQuarter = blur ? [self renderTarget:MTLPixelFormatRGBA16Float
                                          width:std::max<NSUInteger>(1, width / 4)
                                         height:std::max<NSUInteger>(1, height / 4)
                                        samples:1
                                     memoryless:false]
                           : nil;
        _ao = ssao ? [self renderTarget:MTLPixelFormatR8Unorm
                                  width:std::max<NSUInteger>(1, width / 2)
                                 height:std::max<NSUInteger>(1, height / 2)
                                samples:1
                             memoryless:false]
                   : nil;
        _aoBlur = ssao ? [self renderTarget:MTLPixelFormatR8Unorm
                                      width:std::max<NSUInteger>(1, width / 2)
                                     height:std::max<NSUInteger>(1, height / 2)
                                    samples:1
                                 memoryless:false]
                       : nil;
        const NSUInteger bloomWidth = std::max<NSUInteger>(1, width / 2);
        const NSUInteger bloomHeight = std::max<NSUInteger>(1, height / 2);
        NSUInteger levels = 1;
        while (levels < 6 && std::min(bloomWidth, bloomHeight) >> levels >= 8) ++levels;
        MTLTextureDescriptor* bloom = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG11B10Float
                                                                                         width:bloomWidth
                                                                                        height:bloomHeight
                                                                                     mipmapped:YES];
        bloom.mipmapLevelCount = levels;
        bloom.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
        bloom.storageMode = MTLStorageModePrivate;
        _bloom = [_device newTextureWithDescriptor:bloom];
        _skyMask = [self renderTarget:MTLPixelFormatR8Unorm width:bloomWidth height:bloomHeight samples:1 memoryless:false];
        _shafts = [self renderTarget:MTLPixelFormatRG11B10Float
                               width:std::max<NSUInteger>(1, width / 4)
                              height:std::max<NSUInteger>(1, height / 4)
                             samples:1
                          memoryless:false];
        _godMask = [self renderTarget:MTLPixelFormatRGBA16Float
                                width:std::max<NSUInteger>(1, width / 4)
                               height:std::max<NSUInteger>(1, height / 4)
                              samples:1
                           memoryless:false];
        _bloomLevels = [NSMutableArray array];
        for (NSUInteger level = 0; level < levels; ++level) {
            [_bloomLevels addObject:[_bloom newTextureViewWithPixelFormat:MTLPixelFormatRG11B10Float
                                                              textureType:MTLTextureType2D
                                                                   levels:NSMakeRange(level, 1)
                                                                   slices:NSMakeRange(0, 1)]];
        }
    }
    if (!_hdrColor || !_hdrDepth || !_bloom) return nil;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    MTLRenderPassColorAttachmentDescriptor* color = pass.colorAttachments[0];
    color.clearColor = MTLClearColorMake(clearColor.red, clearColor.green, clearColor.blue,
                                         _underwater && _graphics.water ? 1.0 : 0.0);
    color.loadAction = MTLLoadActionClear;
    if (_hdrMultisample) {
        color.texture = _hdrMultisample;
        color.resolveTexture = _hdrColor;
        color.storeAction = MTLStoreActionMultisampleResolve;
    } else {
        color.texture = _hdrColor;
        color.storeAction = MTLStoreActionStore;
    }
    pass.depthAttachment.texture = _hdrDepth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 0.0;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    if (_depthResolved && _depthResolved != _hdrDepth) {
        pass.depthAttachment.resolveTexture = _depthResolved;
        pass.depthAttachment.depthResolveFilter = MTLMultisampleDepthResolveFilterSample0;
        pass.depthAttachment.storeAction = MTLStoreActionMultisampleResolve;
    } else if (_depthResolved) {
        pass.depthAttachment.storeAction = MTLStoreActionStore;
    }
    return pass;
}

- (void)setPictureGamma:(float)gamma contrast:(float)contrast brightness:(float)brightness {
    const float g = std::clamp(std::clamp(gamma, 0.0f, 1.0f), 0.1f, 0.9f) * 0.8f + 0.1f;
    const float c = (1.0f - std::clamp(std::clamp(contrast, 0.0f, 1.0f), 0.1f, 0.9f)) * 0.4f + 0.3f;
    const float b = std::clamp(std::clamp(brightness, 0.0f, 1.0f), 0.1f, 0.9f) * 0.4f + 0.3f;
    const float slope = c / (1.0f - c);
    _pictureRamp = simd_make_float4(slope, 0.5f - 0.5f * slope, 1.0f / (3.0f * g * g + 0.25f), 2.0f * b - 1.0f);
    _pictureOn = std::fabs(_pictureRamp.x - 1.0f) > 1e-4f || std::fabs(_pictureRamp.y) > 1e-4f ||
                 std::fabs(_pictureRamp.z - 1.0f) > 1e-4f || std::fabs(_pictureRamp.w) > 1e-4f;
    if (!_pictureOn) _pictureSource = nil;
}

- (MTLRenderPassDescriptor*)picturePass:(MTLRenderPassDescriptor*)pass
                               drawable:(id<CAMetalDrawable>)drawable
                                   size:(CGSize)size {
    const NSUInteger width = NSUInteger(size.width);
    const NSUInteger height = NSUInteger(size.height);
    if (width == 0 || height == 0) return pass;
    if (!_pictureSource || _pictureSource.width != width || _pictureSource.height != height ||
        _pictureSource.pixelFormat != drawable.texture.pixelFormat) {
        _pictureSource = [self renderTarget:drawable.texture.pixelFormat width:width height:height samples:1 memoryless:false];
    }
    if (!_pictureSource) return pass;
    MTLRenderPassDescriptor* redirected = [pass copy];
    id<MTLTexture> output = drawable.texture;
    if (redirected.colorAttachments[0].resolveTexture == output) {
        redirected.colorAttachments[0].resolveTexture = _pictureSource;
    } else if (redirected.colorAttachments[0].texture == output) {
        redirected.colorAttachments[0].texture = _pictureSource;
    } else {
        return pass;
    }
    _pictureRedirect = true;
    return redirected;
}

- (void)encodePicture:(id<MTLCommandBuffer>)commands target:(id<MTLTexture>)target {
    MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    descriptor.colorAttachments[0].texture = target;
    descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:descriptor name:"picture"];
    [encoder setRenderPipelineState:_picturePipeline];
    [encoder setFragmentTexture:_pictureSource atIndex:0];
    [encoder setFragmentBytes:&_pictureRamp length:sizeof(_pictureRamp) atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

- (void)encodePost:(id<MTLCommandBuffer>)commands view:(MTKView*)view {
    PostParams params{};
    const bool bloomOn = _graphics.bloom > 0 && _bloomLevels.count > 0 && !(_effectOff & (1u << kEffectBloom));
    params.bloom = simd_make_float4(gp::kBloomThreshold, gp::kBloomKnee,
                                    _graphics.bloom / float(std::max<NSUInteger>(1, _bloomLevels.count)),
                                    bloomOn ? gp::kBloomHaze * _graphics.bloom : 0.0f);
    params.tone = simd_make_float4((_effectOff & (1u << kEffectHdr)) ? kToneOffKnee : gp::kToneShoulder, _hdrColor ? float(_hdrColor.width) / float(std::max<NSUInteger>(1, _hdrColor.height)) : 1.0f,
                                   gp::kShaftDecay, gp::kBloomSkyThreshold);
    params.shafts = _shaftSun;
    params.glare = _sunGlare;
    params.shaft_color = simd_make_float4(_shaftColor, _godRays ? kGodRayDecay : 0.0f);
    const bool below = _underwater && _graphics.water;
    params.grade = simd_make_float4(_grade.saturation, _grade.contrast, _grade.warmth, below ? 0.45f : _grade.vignette);
    params.underwater = simd_make_float4(below ? 1.0f : 0.0f, _time, 0.0016f, below ? 0.6f : 5.0f);
    params.picture = _pictureOn ? _pictureRamp : simd_make_float4(1, 0, 1, 0);
    auto pass = [&](id<MTLTexture> target, bool load, const char* name) {
        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = target;
        descriptor.colorAttachments[0].loadAction = load ? MTLLoadActionLoad : MTLLoadActionDontCare;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        return [self encoder:commands pass:descriptor name:name];
    };
    if (_hizPipeline && _depthResolved) {
        id<MTLRenderCommandEncoder> encoder = pass(_hiz[_frameIndex], false, "occlusion");
        [encoder setRenderPipelineState:_hizPipeline];
        [encoder setFragmentTexture:_depthResolved atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        _hizMatrix[_frameIndex] = _viewProjection;
    }
    const bool ssao = _depthResolved && _ao && _aoBlur && !(_underwater && _graphics.water) && !(_effectOff & (1u << kEffectSsao));
    const bool farBlur = _depthResolved && _farHalf && _farQuarter && !_underwater;
    params.far_blur = farBlur ? simd_make_float4(_farClip * kFarBlurStart, _farClip * kFarBlurEnd, kFarBlurAmount, 1.0f)
                              : simd_make_float4(0, 0, 0, 0);
    params.ao = simd_make_float4(ssao ? 1.0f : 0.0f, 0, 0, 0);
    params.heat_params = simd_make_float4(0, _time, 0, _depthResolved ? 1.0f : 0.0f);
    params.ao.y = _projectionParams.x;
    params.ao.z = _projectionParams.y;
    if (_graphics.heat_distortion && !(_underwater && _graphics.water)) {
        uint32_t count = 0;
        const simd_float3 forward = simd_normalize([self forward]);
        std::vector<std::pair<float, const HeatSource*>> fires;
        for (const HeatSource& source : _heatSources) {
            const float distance = simd_distance(source.base, _position);
            if (distance > kHeatReach || simd_dot(source.base - _position, forward) < 50.0f) continue;
            if (![self groupOn:source.group]) continue;
            fires.emplace_back(distance, &source);
        }
        std::sort(fires.begin(), fires.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [distance, source] : fires) {
            if (count >= kMaxHeat) break;
            const simd_float3 flame = source->base;
            const float plumeHeight = source->height * kHeatRise;
            const float plumeWidth = source->width * kHeatSpread;
            const float depth = simd_dot(flame - _position, forward);
            const simd_float4 base = simd_mul(_viewProjection, simd_make_float4(flame, 1));
            const simd_float4 top = simd_mul(_viewProjection, simd_make_float4(flame + simd_make_float3(0, plumeHeight, 0), 1));
            const simd_float3 across = simd_normalize(simd_cross(forward, simd_make_float3(0, 1, 0)));
            const simd_float4 side = simd_mul(_viewProjection, simd_make_float4(flame + across * plumeWidth, 1));
            const simd_float4 ripple = simd_mul(_viewProjection, simd_make_float4(flame + across * (source->width * kHeatRipple), 1));
            if (base.w <= 0 || top.w <= 0 || side.w <= 0) continue;
            const simd_float2 b = simd_make_float2(base.x / base.w * 0.5f + 0.5f, 0.5f - base.y / base.w * 0.5f);
            const simd_float2 t = simd_make_float2(top.x / top.w * 0.5f + 0.5f, 0.5f - top.y / top.w * 0.5f);
            const simd_float2 sd = simd_make_float2(side.x / side.w * 0.5f + 0.5f, 0.5f - side.y / side.w * 0.5f);
            const float width = simd_length(sd - b);
            const float height = simd_length(t - b);
            if (b.x < -0.3f || b.x > 1.3f || b.y < -0.3f || b.y > 1.5f) continue;
            const float fade = 1.0f - smooth_step(kHeatReach * 0.6f, kHeatReach, distance);
            params.heat[count] = simd_make_float4(b.x, b.y, std::max(width, 0.001f), std::max(height, 0.001f));
            const simd_float2 r = simd_make_float2(ripple.x / ripple.w * 0.5f + 0.5f, 0.5f - ripple.y / ripple.w * 0.5f);
            params.heat_depth[count] = simd_make_float4(depth - 60.0f, fade, simd_length(r - b), 1.0f / kHeatRise);
            ++count;
        }
        params.heat_params.x = float(count);
        params.heat_params.z = kHeatStrength;
    }
    if (ssao) {
        SsaoParams ssaoParams;
        ssaoParams.projection = _projectionParams;
        ssaoParams.config = simd_make_float4(kSsaoRadius, kSsaoStrength, kSsaoDistance, _shadowTexel * 2.0f);
        ssaoParams.texel = simd_make_float4(1.0f / float(_depthResolved.width), 1.0f / float(_depthResolved.height), 0, 0);
        ssaoParams.to_world = simd_inverse(look_to_lh(_position, [self forward], simd_make_float3(0, 1, 0)));
        ssaoParams.to_shadow = _shadowNear;
        ssaoParams.sun = simd_make_float4(simd_normalize(to_simd(_skyFrame.sun_light)),
                                          _sunModel && _shadowStrength > 0 ? kSsaoSunLift * _sunFraction : 0.0f);
        id<MTLRenderCommandEncoder> encoder = pass(_ao, false, "ssao");
        [encoder setRenderPipelineState:_ssaoPipeline];
        [encoder setFragmentTexture:_depthResolved atIndex:0];
        [encoder setFragmentTexture:_shadowMap atIndex:1];
        if (_shadowSampler) [encoder setFragmentSamplerState:_shadowSampler atIndex:2];
        [encoder setFragmentBytes:&ssaoParams length:sizeof(ssaoParams) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        encoder = pass(_aoBlur, false, "ssao");
        [encoder setRenderPipelineState:_ssaoBlurPipeline];
        [encoder setFragmentTexture:_ao atIndex:0];
        [encoder setFragmentTexture:_depthResolved atIndex:1];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder setFragmentBytes:&ssaoParams length:sizeof(ssaoParams) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
    if (farBlur) {
        id<MTLRenderCommandEncoder> encoder = pass(_farHalf, false, "far blur");
        [encoder setRenderPipelineState:_farPrefilter];
        [encoder setFragmentTexture:_hdrColor atIndex:0];
        [encoder setFragmentTexture:_depthResolved atIndex:1];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder setFragmentBytes:&params length:sizeof(params) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        if (!_upscale) {
            encoder = pass(_farQuarter, false, "far blur");
            [encoder setRenderPipelineState:_farDown];
            [encoder setFragmentTexture:_farHalf atIndex:0];
            [encoder setFragmentSamplerState:_postSampler atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        }
    }
    const bool shafts = _shaftSun.z > 0 && _shafts && (_godRays ? (_godMask && _depthResolved && _godMaskPipeline && _godZoomPipeline) : _skyMask != nil);
    const bool bloom = _graphics.bloom > 0 && _bloomLevels.count > 0 && !(_effectOff & (1u << kEffectBloom));
    if (bloom || shafts) {
        for (NSUInteger level = 0; level < (bloom ? _bloomLevels.count : 1); ++level) {
            id<MTLRenderCommandEncoder> encoder;
            if (level == 0) {
                MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
                descriptor.colorAttachments[0].texture = _bloomLevels[0];
                descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
                descriptor.colorAttachments[1].texture = _skyMask;
                descriptor.colorAttachments[1].loadAction = MTLLoadActionDontCare;
                descriptor.colorAttachments[1].storeAction = shafts ? MTLStoreActionStore : MTLStoreActionDontCare;
                encoder = [self encoder:commands pass:descriptor name:"bloom"];
            } else {
                encoder = pass(_bloomLevels[level], false, "bloom");
            }
            [encoder setRenderPipelineState:level == 0 ? _bloomPrefilter : _bloomDown];
            [encoder setFragmentTexture:level == 0 ? _hdrColor : _bloomLevels[level - 1] atIndex:0];
            [encoder setFragmentSamplerState:_postSampler atIndex:0];
            [encoder setFragmentBytes:&params length:sizeof(params) atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        }
        for (NSInteger level = bloom ? NSInteger(_bloomLevels.count) - 2 : -1; level >= 0; --level) {
            id<MTLRenderCommandEncoder> encoder = pass(_bloomLevels[NSUInteger(level)], true, "bloom");
            [encoder setRenderPipelineState:_bloomUp];
            [encoder setFragmentTexture:_bloomLevels[NSUInteger(level) + 1] atIndex:0];
            [encoder setFragmentSamplerState:_postSampler atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        }
    }
    if (shafts && _godRays) {
        id<MTLRenderCommandEncoder> encoder = pass(_godMask, false, "god ray mask");
        [encoder setRenderPipelineState:_godMaskPipeline];
        [encoder setFragmentTexture:_hdrColor atIndex:0];
        [encoder setFragmentTexture:_depthResolved atIndex:1];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        encoder = pass(_shafts, false, "god ray zoom");
        [encoder setRenderPipelineState:_godZoomPipeline];
        [encoder setFragmentTexture:_godMask atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder setFragmentBytes:&params length:sizeof(params) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    } else if (shafts) {
        id<MTLRenderCommandEncoder> encoder = pass(_shafts, false, "shafts");
        [encoder setRenderPipelineState:_shaftsPipeline];
        [encoder setFragmentTexture:_skyMask atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder setFragmentBytes:&params length:sizeof(params) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
    MTLRenderPassDescriptor* present = view.currentRenderPassDescriptor;
    if (_upscale && _ldr) {
        present = [MTLRenderPassDescriptor renderPassDescriptor];
        present.colorAttachments[0].texture = _ldr;
        present.colorAttachments[0].storeAction = MTLStoreActionStore;
    }
    if (!present) return;
    present.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:present name:"tonemap"];
    [encoder setRenderPipelineState:_tonemap];
    [encoder setFragmentTexture:_hdrColor atIndex:0];
    [encoder setFragmentTexture:bloom ? _bloomLevels[0] : _black atIndex:1];
    [encoder setFragmentTexture:shafts ? _shafts : _black atIndex:2];
    [encoder setFragmentTexture:ssao ? _aoBlur : _white atIndex:3];
    if (_depthResolved) [encoder setFragmentTexture:_depthResolved atIndex:4];
    [encoder setFragmentTexture:farBlur ? (_upscale ? _farHalf : _farQuarter) : _black atIndex:5];
    [encoder setFragmentSamplerState:_postSampler atIndex:0];
    [encoder setFragmentBytes:&params length:sizeof(params) atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

- (void)bindReflectionEncoder:(id<MTLRenderCommandEncoder>)encoder frame:(const FrameUniforms&)frame {
    [self bindAtmosphere:encoder];
    [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
    [encoder setFragmentBytes:&frame length:sizeof(frame) atIndex:1];
    DynamicLights none{};
    [encoder setFragmentBytes:&none length:sizeof(none) atIndex:6];
    [encoder setFragmentBuffer:_lightTiles[_frameIndex] offset:0 atIndex:9];
    PointShadows noPoints{};
    [encoder setFragmentBytes:&noPoints length:sizeof(noPoints) atIndex:8];
    RoomLights noRooms{};
    noRooms.count = simd_make_uint4(0, 0, _bakedLayers, 0);
    noRooms.params = simd_make_float4(1, 0, 0, _bakedLayers ? _night : 0.0f);
    [encoder setFragmentBytes:&noRooms length:sizeof(noRooms) atIndex:7];
    [encoder setFragmentTexture:_lightmaps atIndex:1];
    id<MTLTexture> environment = _environmentSlot < _textures.size() ? _textures[_environmentSlot] : nil;
    [encoder setFragmentTexture:environment ?: _black atIndex:2];
    [encoder setFragmentTexture:_black atIndex:3];
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    [encoder setFragmentSamplerState:_lightmapSampler atIndex:1];
    if (_shadowSampler) [encoder setFragmentSamplerState:_shadowSampler atIndex:2];
    [encoder setFragmentTexture:_shadowMap atIndex:9];
    [encoder setFragmentTexture:_pointMap atIndex:10];
    [encoder setFragmentTexture:_pointStatic atIndex:11];
    [encoder setFragmentTexture:_flameCubes atIndex:12];
    [encoder setFragmentTexture:_groundMap ?: _black atIndex:13];
    [encoder setDepthStencilState:_depthWrite];
    [encoder setFrontFacingWinding:MTLWindingClockwise];
    [encoder setCullMode:std::getenv("GP_NO_CULL") ? MTLCullModeNone : MTLCullModeBack];
}

- (void)addDistanceAttachment:(MTLRenderPipelineDescriptor*)descriptor write:(bool)write {
    if (!_softParticles && !_deferred) return;
    descriptor.colorAttachments[1].pixelFormat = MTLPixelFormatR16Float;
    descriptor.colorAttachments[1].writeMask = write ? MTLColorWriteMaskRed : MTLColorWriteMaskNone;
    if (!_deferred) return;
    for (NSUInteger i = 2; i < 4; ++i) {
        descriptor.colorAttachments[i].pixelFormat = MTLPixelFormatRGBA8Unorm;
        descriptor.colorAttachments[i].writeMask = write ? MTLColorWriteMaskAll : MTLColorWriteMaskNone;
    }
}

- (void)attachGBuffer:(MTLRenderPassDescriptor*)pass {
    if (!_deferred) return;
    id<MTLTexture> target = pass.colorAttachments[0].texture;
    if (!target) return;
    if (!_gbufferAlbedo || _gbufferAlbedo.width != target.width || _gbufferAlbedo.height != target.height) {
        MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                              width:target.width
                                                                                             height:target.height
                                                                                          mipmapped:NO];
        descriptor.usage = MTLTextureUsageRenderTarget;
        descriptor.storageMode = MTLStorageModeMemoryless;
        _gbufferAlbedo = [_device newTextureWithDescriptor:descriptor];
        _gbufferNormal = [_device newTextureWithDescriptor:descriptor];
        if (!_gbufferAlbedo || !_gbufferNormal) {
            descriptor.storageMode = MTLStorageModePrivate;
            _gbufferAlbedo = [_device newTextureWithDescriptor:descriptor];
            _gbufferNormal = [_device newTextureWithDescriptor:descriptor];
        }
    }
    id<MTLTexture> targets[2] = {_gbufferAlbedo, _gbufferNormal};
    for (NSUInteger i = 0; i < 2; ++i) {
        pass.colorAttachments[2 + i].texture = targets[i];
        pass.colorAttachments[2 + i].loadAction = MTLLoadActionClear;
        pass.colorAttachments[2 + i].clearColor = MTLClearColorMake(0, 0, 0, 0);
        pass.colorAttachments[2 + i].storeAction = MTLStoreActionDontCare;
    }
}

- (void)attachSceneDistance:(MTLRenderPassDescriptor*)pass {
    if (!_softParticles && !_deferred) return;
    id<MTLTexture> target = pass.colorAttachments[0].texture;
    if (!target) return;
    if (!_sceneDistance || _sceneDistance.width != target.width || _sceneDistance.height != target.height) {
        MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                                                                              width:target.width
                                                                                             height:target.height
                                                                                          mipmapped:NO];
        descriptor.textureType = _sampleCount > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
        descriptor.sampleCount = _sampleCount;
        descriptor.usage = MTLTextureUsageRenderTarget;
        descriptor.storageMode = _deepWaterPipeline ? MTLStorageModePrivate : MTLStorageModeMemoryless;
        _sceneDistance = [_device newTextureWithDescriptor:descriptor];
        if (!_sceneDistance) {
            descriptor.storageMode = MTLStorageModePrivate;
            _sceneDistance = [_device newTextureWithDescriptor:descriptor];
        }
    }
    pass.colorAttachments[1].texture = _sceneDistance;
    pass.colorAttachments[1].loadAction = MTLLoadActionClear;
    pass.colorAttachments[1].storeAction = MTLStoreActionDontCare;
    pass.colorAttachments[1].clearColor = MTLClearColorMake(65000.0, 0, 0, 0);
}

- (uint32_t)spriteSlot:(uint32_t)spriteTexture time:(float)time fps:(float)fps looping:(bool)looping {
    const auto& frames = _effects->sprite_textures[spriteTexture].frames;
    size_t frame = 0;
    if (fps > 0 && frames.size() > 1) {
        const auto index = static_cast<size_t>(time * fps);
        frame = looping ? index % frames.size() : std::min(index, frames.size() - 1);
    }
    return _effectTextureSlots[frames[frame]];
}

- (SpriteFrame)spriteFrame:(uint32_t)spriteTexture time:(float)time fps:(float)fps looping:(bool)looping {
    const auto& frames = _effects->sprite_textures[spriteTexture].frames;
    SpriteFrame out;
    if (fps <= 0 || frames.size() < 2) {
        out.slot = out.next = _effectTextureSlots[frames[0]];
        return out;
    }
    const float position = std::max(time, 0.0f) * fps;
    const auto index = static_cast<size_t>(position);
    const size_t current = looping ? index % frames.size() : std::min(index, frames.size() - 1);
    const size_t next = looping ? (current + 1) % frames.size() : std::min(index + 1, frames.size() - 1);
    out.slot = _effectTextureSlots[frames[current]];
    out.next = _effectTextureSlots[frames[next]];
    out.mix = _graphics.smooth_texture_animation && next != current ? position - std::floor(position) : 0.0f;
    return out;
}

- (void)drawSpritesWithFrustum:(const Frustum&)frustum
                       encoder:(id<MTLRenderCommandEncoder>)encoder
                  vertexBuffer:(id<MTLBuffer>)vertexBuffer
                          time:(float)time
                            dt:(float)dt
                      daylight:(const gp::Vec3&)daylight {
    _drawnSprites = 0;
    const bool effects = _effects && _simulator;
    if (effects) {
        gp::ParticleFrame particleFrame;
        particleFrame.dt = dt;
        particleFrame.camera = gp::Vec3{_position.x, _position.y, _position.z};
        particleFrame.radius = kEffectDistance;
        particleFrame.groups = &_groupStates;
        particleFrame.wind = _wind ? _wind->vector() : gp::Vec3{};
        particleFrame.sky_time = gp::sky_time(_clockMinutes);
        std::shared_ptr<const gp::StaticLight> collision = _collision;
        const gp::ParticleTrace trace = [collision](const gp::Vec3& from, const gp::Vec3& to, gp::Vec3& hit, gp::Vec3& normal) {
            return collision && collision->trace(from, to, hit, normal);
        };
        particleFrame.trace = &trace;
        _simulator->update(particleFrame);
    }

    const simd_float3 forward = [self forward];
    const simd_float3 right = simd_make_float3(std::cos(_yaw), 0, -std::sin(_yaw));
    const simd_float3 up = simd_cross(forward, right);
    const simd_float3 world_up = simd_make_float3(0, 1, 0);
    _spriteQuads.clear();

    auto add_quad = [&](simd_float3 center, simd_float3 axis_x, simd_float3 axis_y, uint32_t texture, uint8_t blend,
                        uint32_t color, float soft = 0.0f, uint32_t next = UINT32_MAX, float frame_mix = 0.0f) {
        if (_spriteQuads.size() >= kMaxSprites) return;
        SpriteQuad quad;
        quad.texture = texture;
        quad.next = next == UINT32_MAX ? texture : next;
        quad.frame_mix = frame_mix;
        quad.blend = blend;
        quad.color = color;
        quad.soft = blend == static_cast<uint8_t>(gp::SpriteBlend::Multiply) ? 0.0f : soft;
        quad.corners[0] = center - axis_x + axis_y;
        quad.corners[1] = center + axis_x + axis_y;
        quad.corners[2] = center - axis_x - axis_y;
        quad.corners[3] = center + axis_x - axis_y;
        _spriteQuads.push_back(quad);
    };

    if (effects && _graphics.light_halos) {
        const float day = std::clamp(0.299f * daylight.x + 0.587f * daylight.y + 0.114f * daylight.z, 0.0f, 1.0f);
        const float night = 1.0f - 0.85f * day;
        const uint32_t slot = [self spriteSlot:_effects->glow time:0 fps:0 looping:false];
        const uint8_t additive = static_cast<uint8_t>(gp::SpriteBlend::Add);
        for (uint32_t k = 0; k < _frameLights.count.x; ++k) {
            const simd_float4 light = _frameLights.position_range[k];
            const uint32_t index = _frameLightIndex[k];
            if (index >= _lightHalos.size() || _lightHalos[index].w < 0.5f) continue;
            const simd_float3 position = _lightHalos[index].xyz;
            if ([self sectorHidden:position]) continue;
            const float distance = simd_distance(position, _position);
            const float fade = 1.0f - smooth_step(2500.0f, 4000.0f, distance);
            const float size = std::clamp(light.w * 0.1f, 30.0f, 120.0f);
            if (fade <= 0 || distance < size) continue;
            const simd_float4 color = _frameLights.color[k];
            add_quad(position, right * size, up * size, slot, additive,
                     pack_rgba(color.x * 255.0f, color.y * 255.0f, color.z * 255.0f, gp::kHaloAlpha * night * fade * 255.0f),
                     size * 0.5f);
        }
    }

    static const std::vector<gp::Decal> noDecals;
    static const std::vector<uint32_t> noEmitters;
    for (const gp::Decal& decal : effects ? _effects->decals : noDecals) {
        if (![self groupOn:decal.group]) continue;
        const simd_float3 position = to_simd(decal.transform.position);
        const float reach = std::max(decal.size.x, decal.size.y);
        if (simd_distance(position, _position) > kDecalDistance) continue;
        if ([self sectorHidden:position]) continue;
        gp::Aabb bounds;
        bounds.extend(gp::Vec3{position.x - reach, position.y - reach, position.z - reach});
        bounds.extend(gp::Vec3{position.x + reach, position.y + reach, position.z + reach});
        if (!intersects(frustum, bounds)) continue;
        simd_float3 axis_x;
        simd_float3 axis_y;
        if (decal.camera_align == 2) {
            axis_x = right;
            axis_y = up;
        } else if (decal.camera_align == 1) {
            axis_x = simd_normalize(simd_cross(world_up, simd_make_float3(forward.x, 0, forward.z)));
            axis_y = world_up;
        } else {
            const auto& m = decal.transform.rotation;
            axis_x = simd_make_float3(m[0], m[3], m[6]);
            axis_y = simd_make_float3(m[1], m[4], m[7]);
        }
        const simd_float3 center = position + axis_x * decal.offset.x + axis_y * decal.offset.y;
        const SpriteFrame frame = [self spriteFrame:decal.texture time:time fps:decal.animation_fps looping:true];
        const gp::Vec3 tint = decal.daylight ? gp::Vec3{std::min(daylight.x, 1.0f), std::min(daylight.y, 1.0f), std::min(daylight.z, 1.0f)}
                                             : gp::Vec3{1, 1, 1};
        add_quad(center, axis_x * decal.size.x, axis_y * decal.size.y, frame.slot, static_cast<uint8_t>(decal.blend),
                 pack_rgba(tint.x * 255.0f, tint.y * 255.0f, tint.z * 255.0f, decal.alpha * 255.0f),
                 decal.camera_align != 0 ? std::clamp(std::min(decal.size.x, decal.size.y) * gp::kSoftParticleScale, gp::kSoftParticleMin,
                                                      gp::kSoftParticleMax)
                                         : 0.0f,
                 frame.next, frame.mix);
    }

    static const std::vector<gp::VisualFxDecal> noFxDecals;
    for (const gp::VisualFxDecal& decal : effects && _visualFx ? _visualFx->decals() : noFxDecals) {
        const simd_float3 position = to_simd(decal.transform.position);
        if (simd_distance(position, _position) > kDecalDistance) continue;
        const auto& m = decal.transform.rotation;
        const simd_float3 axis_x = simd_make_float3(m[0], m[3], m[6]);
        const simd_float3 axis_y = simd_make_float3(m[1], m[4], m[7]);
        const SpriteFrame frame = [self spriteFrame:decal.sprite time:decal.age fps:decal.fps looping:decal.looping];
        add_quad(position, axis_x * decal.size.x, axis_y * decal.size.y, frame.slot, decal.blend,
                 pack_rgba(255.0f, 255.0f, 255.0f, decal.alpha * 255.0f),
                 std::clamp(std::min(decal.size.x, decal.size.y) * gp::kSoftParticleScale, gp::kSoftParticleMin, gp::kSoftParticleMax),
                 frame.next, frame.mix);
    }

    for (uint32_t emitter : effects ? _simulator->active_emitters() : noEmitters) {
        const gp::ParticleDef& def = _simulator->definition(emitter);
        const gp::Emitter& source = _simulator->emitter(emitter);
        if (_simulator->particles(emitter).empty() || [self sectorHidden:to_simd(source.transform.position)]) continue;
        const auto& m = source.transform.rotation;
        const simd_float3 vobRight = simd_make_float3(m[0], m[3], m[6]);
        const simd_float3 vobAt = simd_make_float3(m[2], m[5], m[8]);
        const float range = def.alpha_end != def.alpha_start ? 1.0f / (def.alpha_end - def.alpha_start) : 1.0f;
        const SpriteFrame shared = [self spriteFrame:def.texture time:time fps:def.texture_fps looping:true];
        for (const gp::Particle& particle : _simulator->particles(emitter)) {
            const simd_float3 p = to_simd(particle.world);
            const simd_float3 toParticle = p - _position;
            if (simd_dot(toParticle, forward) <= gp::kParticleNearCut) continue;
            float alpha = particle.alpha;
            if (def.texture_mode == 2) {
                const float g = std::abs((particle.alpha - def.alpha_start) * range);
                const float k = g < 0.5f ? (std::sin(2.0f * float(M_PI) * g - float(M_PI) * 0.5f) + 1.0f) * 0.5f
                                         : 1.0f - (std::sin(2.0f * float(M_PI) * (g - 0.5f) - float(M_PI) * 0.5f) + 1.0f) * 0.5f;
                alpha = k * particle.alpha;
            }
            auto byte = [](float v) { return float(static_cast<int>(std::max(v, 0.0f)) & 0xFF); };
            const uint32_t color = pack_rgba(byte(particle.color.x), byte(particle.color.y), byte(particle.color.z),
                                             byte(alpha) * std::clamp(source.alpha, 0.0f, 1.0f));
            const SpriteFrame frame = def.texture_looping
                                          ? shared
                                          : [self spriteFrame:def.texture time:particle.age fps:def.texture_fps looping:false];
            const float sx = particle.size.x;
            const float sy = particle.size.y;
            simd_float3 axisX = right * sx;
            simd_float3 axisY = up * sy;
            if (def.orientation == gp::ParticleOrientation::Vob) {
                axisX = vobRight * sx;
                axisY = vobAt * sy;
            } else if (def.orientation == gp::ParticleOrientation::Velocity ||
                       def.orientation == gp::ParticleOrientation::Velocity3d) {
                const simd_float3 v = to_simd(particle.velocity);
                const simd_float3 view = simd_make_float3(simd_dot(v, right), simd_dot(v, up), simd_dot(v, forward));
                const float length = simd_length(view);
                if (length > 0) {
                    const simd_float3 d = view / length;
                    if (def.orientation == gp::ParticleOrientation::Velocity) {
                        axisX = (right * -d.y + up * d.x) * sx;
                        axisY = (right * d.x + up * d.y) * sy;
                    } else {
                        const simd_float2 perp = simd_normalize(simd_make_float2(-d.y, d.x) + simd_make_float2(1e-9f, 0));
                        axisX = (right * perp.x + up * perp.y) * sx;
                        axisY = (right * d.x + up * d.y + forward * d.z) * sy;
                    }
                }
            }
            add_quad(p, axisX, axisY, frame.slot, static_cast<uint8_t>(def.blend), color,
                     std::clamp(std::min(sx, sy) * gp::kSoftParticleScale, gp::kSoftParticleMin, gp::kSoftParticleMax),
                     frame.next, frame.mix);
        }
    }
    if (effects && _underwater && _effects->underwater_pfx >= 0) {
        const gp::ParticleDef& def = _effects->definitions[static_cast<size_t>(_effects->underwater_pfx)];
        _specks.update(dt, gp::Vec3{_position.x, _position.y, _position.z}, int(def.pps), def.shape_dim, def.size_start,
                       def.life);
        if (!_graphics.water) {
            const uint32_t slot = [self spriteSlot:def.texture time:time fps:def.texture_fps looping:def.texture_looping];
            const uint32_t color = pack_rgba(def.color_start.x, def.color_start.y, def.color_start.z, def.alpha_start);
            for (const gp::UnderwaterSpeck& speck : _specks.specks()) {
                const simd_float3 p = to_simd(speck.position);
                if (simd_dot(p - _position, forward) <= 0) continue;
                add_quad(p, right * speck.size.x, up * speck.size.y, slot, static_cast<uint8_t>(def.blend), color);
            }
        } else {
            const uint32_t slot = [self spriteSlot:_effects->glow time:0 fps:0 looping:false];
            const float day = std::clamp(0.299f * daylight.x + 0.587f * daylight.y + 0.114f * daylight.z, 0.15f, 1.0f);
            const uint8_t additive = static_cast<uint8_t>(gp::SpriteBlend::Add);
            uint32_t index = 0;
            for (const gp::UnderwaterSpeck& speck : _specks.specks()) {
                const float seed = float(index++) * 1.731f;
                const float h = std::fmod(std::abs(std::sin(seed * 12.9898f) * 43758.5453f), 1.0f);
                const simd_float3 drift = simd_make_float3(std::sin(time * 0.31f + seed), std::sin(time * 0.23f + seed * 1.3f) * 0.6f,
                                                           std::cos(time * 0.27f + seed * 0.7f)) * 18.0f;
                const simd_float3 p = to_simd(speck.position) + drift;
                if (simd_dot(p - _position, forward) <= 10.0f) continue;
                const float fade = speck.life > 0 ? std::clamp(std::min(speck.age, speck.life - speck.age) / 2.0f, 0.0f, 1.0f) : 1.0f;
                const float size = 0.5f + 0.7f * h;
                add_quad(p, right * size, up * size, slot, additive,
                         pack_rgba(120.0f * day, 160.0f * day, 165.0f * day, fade * 70.0f), size);
            }
        }
    }
    if (effects && !_effects->flares.empty()) {
        const float range = std::min(_vobFar, gp::kLensFlareMaxDistance);
        const float step = dt * 1000.0f * gp::kLensFlareFadePerMs;
        const uint8_t additive = static_cast<uint8_t>(gp::SpriteBlend::Add);
        for (const gp::FlareEmitter& emitter : _effects->flares) {
            if (![self groupOn:emitter.group]) continue;
            const simd_float3 position = to_simd(emitter.position);
            const simd_float3 offset = position - _position;
            const float depth = simd_dot(offset, forward);
            if (depth <= 0 || depth >= range) continue;
            if ([self sectorHidden:position]) continue;
            const gp::LensFlareFxDef& fx = _effects->flare_fx[emitter.fx];
            bool visible = true;
            if (fx.visibility != gp::LensFlareVisibility::Always) {
                gp::Aabb point;
                point.extend(emitter.position);
                visible = intersects(frustum, point);
                if (visible && _collision) {
                    const simd_float3 end = _position + offset * gp::kLensFlareTraceScale;
                    visible = !_collision->occluded(gp::Vec3{_position.x, _position.y, _position.z}, gp::Vec3{end.x, end.y, end.z});
                }
                if (!visible && fx.visibility == gp::LensFlareVisibility::GlowOnly) continue;
            }
            std::vector<float>& fades = _flareFades[emitter.fx];
            for (size_t k = 0; k < fx.flares.size(); ++k) {
                const gp::LensFlareDef& flare = fx.flares[k];
                if (flare.type != gp::LensFlareType::Glow) continue;
                const float alpha = gp::lens_flare_alpha(flare, depth);
                if (alpha <= 0) continue;
                fades[k] = std::clamp(fades[k] + (visible ? step : -step), 0.0f, 1.0f);
                if (fades[k] <= 0) continue;
                const simd_float3 center = _position + offset * ((depth - gp::kLensFlareGlowPull) / depth);
                const uint32_t slot = [self spriteSlot:_effects->flare_sprites[emitter.fx][k] time:0 fps:0 looping:false];
                add_quad(center, right * flare.size, up * flare.size, slot, additive,
                         pack_rgba(emitter.color.x, emitter.color.y, emitter.color.z, alpha * fades[k]));
            }
        }
    }
    const int32_t sunFlare = _graphics.lens_flare_rings && _effects && _effects->sun_flare_rings >= 0 ? _effects->sun_flare_rings
                                                                                                     : (_effects ? _effects->sun_flare : -1);
    if (effects && sunFlare >= 0 && !(_underwater && _graphics.water)) {
        const gp::LensFlareFxDef& fx = _effects->flare_fx[sunFlare];
        const simd_float3 sun = to_simd(_skyFrame.sun_direction);
        bool visible = sun.y > 0 && _skyFrame.sun_alpha * 255.0f > 50.0f;
        if (visible && _collision) {
            const simd_float3 end = _position + sun * gp::kSunFlareTraceDistance;
            visible = !_collision->occluded(gp::Vec3{_position.x, _position.y, _position.z}, gp::Vec3{end.x, end.y, end.z});
        }
        if (_gothic1) {
            _sunFlareFade = visible ? 1.0f : 0.0f;
        } else {
            _sunFlareFade = std::clamp(_sunFlareFade + (visible ? 1.0f : -1.0f) * dt * 1000.0f * gp::kLensFlareFadePerMs,
                                       0.0f, 1.0f);
        }
        const float facing = simd_dot(sun, forward);
        const float alpha = gp::sun_flare_alpha(facing, _skyFrame.sun_alpha, _rainWeight) * _sunFlareFade;
        const float t = std::tan(_fovY * 0.5f);
        const simd_float2 ndc = simd_make_float2(simd_dot(sun, right) / (facing * t * _viewAspect), simd_dot(sun, up) / (facing * t));
        if (alpha > 0 && facing > 0 && std::abs(ndc.x) <= 1 && std::abs(ndc.y) <= 1) {
            const uint8_t additive = static_cast<uint8_t>(gp::SpriteBlend::Add);
            for (size_t k = 0; k < fx.flares.size(); ++k) {
                const gp::LensFlareDef& flare = fx.flares[k];
                const simd_float2 at = ndc - ndc * flare.pos_scale;
                const float depth = flare.size;
                const simd_float3 center = _position + forward * depth + right * (at.x * depth * t * _aspect) +
                                           up * (at.y * depth * t);
                const uint32_t slot = [self spriteSlot:_effects->flare_sprites[sunFlare][k] time:0 fps:0 looping:false];
                add_quad(center, right * gp::kLensFlareQuadHalfSize, up * gp::kLensFlareQuadHalfSize, slot, additive,
                         pack_rgba(flare.color.x, flare.color.y, flare.color.z, alpha));
            }
        }
    }
    [self updateWaterRings:dt];
    if (_ringSlot != UINT32_MAX && !_waterRings.empty() && !(_graphics.water && _graphics.water_ripples)) {
        const uint8_t add = static_cast<uint8_t>(gp::SpriteBlend::Add);
        for (const WaterRing& ring : _waterRings) {
            const float t = ring.age / (ring.life + 5.0f);
            const float size = ring.start + (ring.end - ring.start) * t;
            const float fade = 1.0f - std::min(ring.age / ring.life, 1.0f);
            add_quad(ring.at + simd_make_float3(0, _ringLift, 0), simd_make_float3(size, 0, 0), simd_make_float3(0, 0, size), _ringSlot, add,
                     pack_rgba(200, uint8_t(200.0f + 55.0f * t), 255, uint8_t(80.0f * fade)));
        }
    }
    if (_actors && _collision && _shadowSlot != UINT32_MAX) {
        if (_shadowSizes.size() != _actors->actors.size()) _shadowSizes.assign(_actors->actors.size(), simd_make_float2(-1, -1));
        const uint8_t multiply = static_cast<uint8_t>(gp::SpriteBlend::Multiply);
        for (size_t a = 0; a < _actors->actors.size(); ++a) {
            const gp::Actor& actor = _actors->actors[a];
            const gp::Vec3& p = actor.transform.position;
            if (simd_distance(simd_make_float3(p.x, p.y, p.z), _position) >= kGroundShadowDistance) continue;
            bool fireShadow = false;
            for (int slot = 0; slot < kPointSlots; ++slot) {
                const simd_float4 l = _pointShadows.light[slot];
                fireShadow = fireShadow || (_pointShadows.strength[slot] > 0.5f &&
                                            simd_distance(l.xyz, simd_make_float3(p.x, p.y + 90.0f, p.z)) < l.w * 0.8f);
            }
            if (fireShadow) continue;
            const gp::ActorAsset& asset = _actors->assets[actor.asset];
            const gp::Aabb& box = asset.hierarchy.bbox;
            if (box.empty()) continue;
            const gp::Vec3& root = asset.hierarchy.root_translation;
            gp::Aabb world;
            for (int corner = 0; corner < 8; ++corner) {
                const gp::Vec3 local{((corner & 1) ? box.max.x : box.min.x) + root.x,
                                     ((corner & 2) ? box.max.y : box.min.y) + root.y,
                                     ((corner & 4) ? box.max.z : box.min.z) + root.z};
                const gp::Vec3 scaled{local.x * actor.scale.x, local.y * actor.scale.y, local.z * actor.scale.z};
                world.extend(actor.transform.apply(scaled));
            }
            const gp::Vec3 center = world.center();
            float ground = 0;
            uint32_t light = 0;
            gp::Vec3 normal{0, 1, 0};
            if (!_collision->ground(gp::Vec3{center.x, world.min.y + 50.0f, center.z}, 1000.0f, ground, light, nullptr,
                                    &normal)) {
                continue;
            }
            if (_shadowStrength > 0.1f && (light_color(light).w > 0.5f || light_color(actor.light).w > 0.5f)) continue;
            ground += 2.0f;
            const float height = world.max.y - world.min.y;
            const float above = std::abs(world.min.y - ground);
            if (height <= 0 || above >= height) continue;
            const float scale = std::min(1.0f - above / height, 0.9f);
            const simd_float2 target = simd_make_float2(std::clamp((world.max.x - world.min.x) * scale, 10.0f, 200.0f),
                                                        std::clamp((world.max.z - world.min.z) * scale, 10.0f, 200.0f));
            simd_float2& size = _shadowSizes[a];
            size = size.x < 0 ? target : size + (target - size) * std::min(dt, 1.0f);
            const simd_float3 up = simd_make_float3(normal.x, normal.y, normal.z);
            const simd_float3 side = simd_normalize(simd_make_float3(1, 0, 0) - up * up.x);
            const simd_float3 depth = simd_cross(side, up);
            add_quad(simd_make_float3(center.x, ground, center.z), side * (size.x * 0.5f), depth * (size.y * 0.5f),
                     _shadowSlot, multiply, pack_rgba(255, 255, 255, 255));
        }
    }
    if (_rain) {
        const gp::Vec3 camera{_position.x, _position.y, _position.z};
        _rain->update(dt * 1000.0f, _rainWeight, camera, gp::Vec3{forward.x, forward.y, forward.z},
                      _wind ? _wind->vector() : gp::Vec3{});
        auto byte = [](float v) { return int(std::clamp(v * 255.0f * 255.0f / 256.0f, 0.0f, 255.0f)); };
        const int r = byte(daylight.x);
        const int g = byte(daylight.y);
        const int b = byte(daylight.z);
        const int grey = (77 * r + 150 * g + 29 * b) >> 8;
        auto tint = [&](int c) { return float(grey + (((c - grey) * 110) >> 8)); };
        const float cull = simd_dot(forward, _position) + 15.0f;
        const uint8_t blend = static_cast<uint8_t>(gp::SpriteBlend::Blend);
        const uint32_t dropSlot = _rain->snow() ? _rainSlots[3] : _rainSlots[0];
        if (dropSlot != UINT32_MAX) {
            const uint32_t color = pack_rgba(tint(r), tint(g), tint(b), 255);
            const simd_float3 streak = to_simd(_rain->streak());
            for (const gp::RainDrop& drop : _rain->drops()) {
                const simd_float3 head = to_simd(_rain->drop_position(drop));
                if (simd_dot(forward, head) <= cull) continue;
                const simd_float3 center = head + streak * 0.5f;
                const simd_float3 side = simd_cross(streak, center - _position);
                const float length = simd_length(side);
                if (length <= 0) continue;
                add_quad(center, side * (_rain->streak_width() / length), streak * 0.5f, dropSlot, blend, color);
            }
        }
        if (_rainSlots[1] != UINT32_MAX) {
            for (const gp::RainSplash& splash : _rain->splashes()) {
                const simd_float3 position = to_simd(splash.position);
                if (simd_dot(forward, position) <= cull) continue;
                const simd_float3 normal = to_simd(splash.normal);
                simd_float3 u = simd_cross(normal, simd_make_float3(0, 0, 1));
                if (simd_length(u) < 0.01f) u = simd_cross(normal, simd_make_float3(1, 0, 0));
                u = simd_normalize(u);
                const simd_float3 v = simd_cross(normal, u);
                const float size = (1.0f - splash.time) * gp::RainEffect::kSplashSize;
                add_quad(position, u * size, v * size, _rainSlots[1], blend,
                         pack_rgba(tint(r), tint(g), tint(b), float(int(splash.time * 200.0f) + 55)));
            }
        }
    }
    if (effects && _simulation) {
        const uint8_t multiply = static_cast<uint8_t>(gp::SpriteBlend::Multiply);
        const uint32_t markSlot = [self spriteSlot:_effects->burn_mark time:0 fps:0 looping:false];
        for (const gp::QuadMark& mark : _simulation->quad_marks()) {
            const simd_float3 center = simd_make_float3(mark.position.x, mark.position.y, mark.position.z);
            if (simd_distance(center, _position) > kDecalDistance) continue;
            add_quad(center, simd_make_float3(mark.axis_u.x, mark.axis_u.y, mark.axis_u.z),
                     simd_make_float3(mark.axis_v.x, mark.axis_v.y, mark.axis_v.z), markSlot, multiply, pack_rgba(255, 255, 255, 255));
        }
        const uint8_t blended = static_cast<uint8_t>(gp::SpriteBlend::Blend);
        for (const gp::BloodVob& vob : _simulation->blood_vobs()) {
            const uint32_t color = pack_rgba(255, 255, 255, std::clamp(vob.alpha, 0.0f, 1.0f) * 255.0f);
            for (const gp::BloodMark& mark : vob.marks) {
                const simd_float3 center = simd_make_float3(mark.quad.position.x, mark.quad.position.y, mark.quad.position.z);
                if (simd_distance(center, _position) > kDecalDistance) continue;
                const auto sprite = _effects->visual_sprites.find(mark.texture);
                if (sprite == _effects->visual_sprites.end()) continue;
                const float shown = mark.scale > 0.0f ? 1.0f / mark.scale : 1.0f;
                const float across = mark.wall ? 1.0f : shown;
                add_quad(center, simd_make_float3(mark.quad.axis_u.x, mark.quad.axis_u.y, mark.quad.axis_u.z) * across,
                         simd_make_float3(mark.quad.axis_v.x, mark.quad.axis_v.y, mark.quad.axis_v.z) * shown,
                         [self spriteSlot:sprite->second time:0 fps:0 looping:false], blended, color);
            }
        }
        const uint8_t additive = static_cast<uint8_t>(gp::SpriteBlend::Add);
        for (const gp::LightningFlash& flash : _simulation->flashes()) {
            const SpriteFrame frame = [self spriteFrame:_effects->flash time:flash.age() fps:gp::kFlashTextureFps looping:true];
            for (const gp::FlashStrip& strip : flash.strips()) {
                const auto& points = strip.points;
                if (points.size() < 2 || _spriteQuads.size() + points.size() >= kMaxSprites) continue;
                const auto point = [](const gp::Vec3& p) { return simd_make_float3(p.x, p.y, p.z); };
                const simd_float3 across = simd_cross(forward, point(points.back()) - point(points.front()));
                if (simd_length(across) <= 0.0f) continue;
                const simd_float3 side = simd_normalize(across) * strip.width;
                const uint32_t color = pack_rgba(255, 255, 255, strip.alpha);
                for (size_t i = 0; i + 1 < points.size(); ++i) {
                    const simd_float3 a = point(points[i]);
                    const simd_float3 b = point(points[i + 1]);
                    SpriteQuad quad;
                    quad.texture = frame.slot;
                    quad.next = frame.next;
                    quad.frame_mix = frame.mix;
                    quad.blend = additive;
                    quad.color = color;
                    quad.corners[0] = a - side;
                    quad.corners[1] = a + side;
                    quad.corners[2] = b - side;
                    quad.corners[3] = b + side;
                    _spriteQuads.push_back(quad);
                }
            }
        }
    }
    if (_spriteQuads.empty()) {
        return;
    }

    if (effects && _simulation) {
        const uint32_t strip = [self spriteSlot:_effects->arrow_strip time:0 fps:0 looping:false];
        const uint8_t blend = static_cast<uint8_t>(gp::SpriteBlend::Blend);
        for (const gp::NpcSimulation::Arrow& arrow : _simulation->arrows()) {
            const auto& trail = arrow.trail;
            if (trail.size() < 2 || _spriteQuads.size() + trail.size() >= kMaxSprites) continue;
            const auto point = [](const gp::Vec3& p) { return simd_make_float3(p.x, p.y, p.z); };
            const simd_float3 across = simd_cross(forward, point(trail.back().position) - point(trail.front().position));
            if (simd_length(across) <= 0.0f) continue;
            const simd_float3 side = simd_normalize(across) * kArrowStripWidth;
            for (size_t i = 0; i + 1 < trail.size(); ++i) {
                const simd_float3 a = point(trail[i].position);
                const simd_float3 b = point(trail[i + 1].position);
                SpriteQuad quad;
                quad.texture = quad.next = strip;
                quad.blend = blend;
                quad.corners[0] = a + side;
                quad.corners[1] = a - side;
                quad.corners[2] = b + side;
                quad.corners[3] = b - side;
                quad.corner_colors = true;
                const uint32_t near = pack_rgba(255, 255, 255, trail[i].alpha);
                const uint32_t far = pack_rgba(255, 255, 255, trail[i + 1].alpha);
                quad.colors[0] = quad.colors[1] = near;
                quad.colors[2] = quad.colors[3] = far;
                _spriteQuads.push_back(quad);
            }
        }
    }
    std::stable_sort(_spriteQuads.begin(), _spriteQuads.end(), [](const SpriteQuad& a, const SpriteQuad& b) {
        if (a.blend != b.blend) return a.blend < b.blend;
        return a.texture != b.texture ? a.texture < b.texture : a.next < b.next;
    });
    auto* vertices = static_cast<SpriteVertex*>(vertexBuffer.contents);
    static const float uvs[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    for (size_t q = 0; q < _spriteQuads.size(); ++q) {
        for (int corner = 0; corner < 4; ++corner) {
            SpriteVertex& v = vertices[q * 4 + corner];
            const simd_float3& p = _spriteQuads[q].corners[corner];
            v.position[0] = p.x;
            v.position[1] = p.y;
            v.position[2] = p.z;
            v.uv[0] = uvs[corner][0];
            v.uv[1] = uvs[corner][1];
            v.color = _spriteQuads[q].corner_colors ? _spriteQuads[q].colors[corner] : _spriteQuads[q].color;
            v.soft = _spriteQuads[q].soft;
            v.frame_mix = _spriteQuads[q].frame_mix;
        }
    }

    [encoder setVertexBuffer:vertexBuffer offset:0 atIndex:0];
    [encoder setDepthStencilState:_depthRead];
    size_t first = 0;
    while (first < _spriteQuads.size()) {
        size_t last = first + 1;
        while (last < _spriteQuads.size() && _spriteQuads[last].blend == _spriteQuads[first].blend &&
               _spriteQuads[last].texture == _spriteQuads[first].texture && _spriteQuads[last].next == _spriteQuads[first].next) {
            ++last;
        }
        const SpriteQuad& head = _spriteQuads[first];
        id<MTLTexture> texture = head.texture < _textures.size() ? _textures[head.texture] : nil;
        id<MTLTexture> next = head.next < _textures.size() ? _textures[head.next] : nil;
        [encoder setRenderPipelineState:_spritePipelines[head.blend]];
        [encoder setFragmentTexture:texture ?: _white atIndex:0];
        [encoder setFragmentTexture:next ?: texture ?: _white atIndex:7];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:(last - first) * 6
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:_spriteIndices
                     indexBufferOffset:first * 6 * sizeof(uint32_t)];
        ++_drawCalls;
        first = last;
    }
    _drawnSprites = _spriteQuads.size();
}

- (void)cullShadow:(const Frustum&)frustum
             ranges:(std::vector<uint32_t>&)ranges
              draws:(std::vector<ObjectDraw>&)draws
             buffer:(id<MTLBuffer>)buffer
               base:(uint32_t)base
            animated:(bool)animated {
    const gp::SceneGeometry& scene = *_scene;
    ranges.clear();
    if (!animated) {
        for (uint32_t c = 0; c < scene.cells.size(); ++c) {
            if (!intersects(frustum, scene.cells[c].bounds)) continue;
            [self appendWorldRanges:c
                             shadow:true
                                 to:[&](uint32_t r) {
                                     const MaterialState& material = _materials[_drawRanges[r].material];
                                     if (material.blend == Blend::Opaque && !material.water) ranges.push_back(r);
                                 }];
        }
    }
    const auto slots = static_cast<uint32_t>(_slotAsset.size());
    std::vector<uint32_t> counts(slots, 0);
    std::vector<std::pair<uint32_t, uint32_t>> casters;
    for (uint32_t i = 0; i < scene.instances.size(); ++i) {
        const uint32_t asset = scene.instances[i].asset;
        if ((_assetMorph[asset] >= 0) != animated) continue;
        if (!intersects(frustum, scene.instances[i].bounds)) continue;
        const uint32_t level = animated ? 0 : [self lodLevel:i eye:_position];
        if (level == gp::kLodHidden) continue;
        const uint32_t slot = _assetSlot[asset] + std::min(level, scene.assets[asset].lod_count);
        casters.emplace_back(i, slot);
        ++counts[slot];
    }
    draws.clear();
    std::vector<uint32_t> cursor(slots);
    uint32_t offset = base;
    for (uint32_t slot = 0; slot < slots; ++slot) {
        cursor[slot] = offset;
        if (counts[slot] > 0) draws.push_back(ObjectDraw{_slotAsset[slot], offset, counts[slot], _slotLevel[slot]});
        offset += counts[slot];
    }
    auto* destination = static_cast<InstanceData*>(buffer.contents);
    for (const auto& [i, slot] : casters) {
        InstanceData& data = destination[cursor[slot]++];
        data = _instanceData[i];
        data.fade.x = 1.0f;
    }
}

- (simd_float4x4)sunCascade:(int)cascade light:(simd_float3)toLight forward:(simd_float3)forward {
    const simd_float3 side = simd_cross(toLight, forward);
    simd_float3 ahead = simd_cross(side, toLight);
    ahead = simd_length(ahead) > 1e-4f ? simd_normalize(ahead) : simd_make_float3(0, 0, 0);
    const float extent = kShadowExtent[cascade];
    const simd_float3 center = _position + ahead * (kShadowAhead * extent);
    const simd_float3 eye = center + toLight * kShadowBack;
    const simd_float3 z = -toLight;
    const simd_float3 up = std::fabs(z.y) < 0.999f ? simd_make_float3(0, 1, 0) : simd_make_float3(1, 0, 0);
    const simd_float3 x = simd_normalize(simd_cross(up, z));
    const simd_float3 y = simd_cross(z, x);
    return simd_matrix(simd_make_float4(x.x / extent, y.x / extent, z.x / kShadowDepth, 0),
                       simd_make_float4(x.y / extent, y.y / extent, z.y / kShadowDepth, 0),
                       simd_make_float4(x.z / extent, y.z / extent, z.z / kShadowDepth, 0),
                       simd_make_float4(-simd_dot(x, eye) / extent, -simd_dot(y, eye) / extent,
                                        -simd_dot(z, eye) / kShadowDepth, 1));
}

- (void)fillTiles:(uint32_t*)masks spheres:(const simd_float4*)spheres count:(uint32_t)count {
    const uint32_t tile = 1u << kLightTileShift;
    const uint32_t width = _tileWidth;
    const uint32_t height = _tileHeight;
    const uint32_t columns = _tileColumns;
    const uint32_t rows = _tileRows;
    std::fill(masks, masks + columns * rows, 0u);
    const simd_float3 forward = simd_normalize([self forward]);
    for (uint32_t i = 0; i < count && i < 32; ++i) {
        const simd_float3 center = spheres[i].xyz;
        const float radius = spheres[i].w;
        uint32_t x0 = 0;
        uint32_t y0 = 0;
        uint32_t x1 = columns;
        uint32_t y1 = rows;
        bool full = simd_dot(center - _position, forward) - radius * 1.8f < kNear * 2.0f;
        if (!full) {
            float minX = 1e9f;
            float minY = 1e9f;
            float maxX = -1e9f;
            float maxY = -1e9f;
            for (int corner = 0; corner < 8; ++corner) {
                const simd_float4 p = simd_make_float4(center.x + (corner & 1 ? radius : -radius), center.y + (corner & 2 ? radius : -radius),
                                                       center.z + (corner & 4 ? radius : -radius), 1.0f);
                const simd_float4 c = simd_mul(_tileMatrix, p);
                if (c.w <= kNear) {
                    full = true;
                    break;
                }
                const float u = (c.x / c.w * 0.5f + 0.5f) * float(width);
                const float v = (0.5f - c.y / c.w * 0.5f) * float(height);
                minX = std::min(minX, u);
                maxX = std::max(maxX, u);
                minY = std::min(minY, v);
                maxY = std::max(maxY, v);
            }
            if (!full) {
                if (maxX < 0 || maxY < 0 || minX >= float(width) || minY >= float(height)) continue;
                x0 = uint32_t(std::clamp(minX, 0.0f, float(width - 1))) / tile;
                y0 = uint32_t(std::clamp(minY, 0.0f, float(height - 1))) / tile;
                x1 = uint32_t(std::clamp(maxX, 0.0f, float(width - 1))) / tile + 1;
                y1 = uint32_t(std::clamp(maxY, 0.0f, float(height - 1))) / tile + 1;
            }
        }
        const uint32_t bit = 1u << i;
        for (uint32_t y = y0; y < y1; ++y) {
            for (uint32_t x = x0; x < x1; ++x) masks[y * columns + x] |= bit;
        }
    }
}

- (void)buildLightTiles:(CGSize)size matrix:(simd_float4x4)matrix {
    const uint32_t tile = 1u << kLightTileShift;
    _tileWidth = std::max(1u, uint32_t(size.width));
    _tileHeight = std::max(1u, uint32_t(size.height));
    _tileColumns = (_tileWidth + tile - 1) / tile;
    _tileRows = (_tileHeight + tile - 1) / tile;
    _tileMatrix = matrix;
    const size_t bytes = size_t(_tileColumns) * _tileRows * 2 * sizeof(uint32_t);
    if (!_lightTiles[_frameIndex] || _lightTiles[_frameIndex].length < bytes) {
        _lightTiles[_frameIndex] = [_device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    }
    auto* masks = static_cast<uint32_t*>(_lightTiles[_frameIndex].contents);
    [self fillTiles:masks spheres:_frameLights.position_range count:_frameLights.count.x];
    std::fill(masks + _tileColumns * _tileRows, masks + 2 * _tileColumns * _tileRows, ~0u);
    _frameLights.count.y = _tileColumns;
    _frameLights.count.z = kLightTileShift;
    _frameLights.count.w = 1;
}

- (void)buildSpillTiles:(RoomLights&)rooms {
    if (!_lightTiles[_frameIndex] || _tileColumns == 0) return;
    const uint32_t tiles = _tileColumns * _tileRows;
    auto* masks = static_cast<uint32_t*>(_lightTiles[_frameIndex].contents) + tiles;
    [self fillTiles:masks spheres:rooms.spill_position_range count:rooms.count.y];
    rooms.count.w = tiles;
}

- (void)encodeMotion:(id<MTLCommandBuffer>)commands {
    if (!_depthResolved || !_motionPipeline) return;
    if (_historyReset) _previousViewProjection = _viewProjection;
    MotionUniforms m{simd_inverse(_jitteredViewProjection), _jitteredViewProjection, _viewProjection, _previousViewProjection,
                     simd_make_float4(_position, 1)};
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = _motion;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:"motion"];
    [encoder setRenderPipelineState:_motionPipeline];
    [encoder setFragmentBytes:&m length:sizeof(m) atIndex:0];
    [encoder setFragmentTexture:_depthResolved atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    if (_actors && !_actors->actors.empty()) {
        MTLRenderPassDescriptor* actors = [MTLRenderPassDescriptor renderPassDescriptor];
        actors.colorAttachments[0].texture = _motion;
        actors.colorAttachments[0].loadAction = MTLLoadActionLoad;
        actors.colorAttachments[0].storeAction = MTLStoreActionStore;
        actors.depthAttachment.texture = _depthResolved;
        actors.depthAttachment.loadAction = MTLLoadActionLoad;
        actors.depthAttachment.storeAction = MTLStoreActionDontCare;
        encoder = [self encoder:commands pass:actors name:"motion"];
        [encoder setDepthStencilState:_motionDepth];
        [encoder setDepthBias:0.0f slopeScale:1.0f clamp:0.0f];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setVertexBytes:&m length:sizeof(m) atIndex:6];
        tPass.motion = true;
        [self drawActorsWithFrustum:make_frustum(_jitteredViewProjection)
                            encoder:encoder
                         boneBuffer:_boneBuffers[_frameIndex]
                          firstBone:0
                          boneLimit:UINT32_MAX];
        tPass.motion = false;
        [encoder endEncoding];
        _actorPrevious.resize(_actors->actors.size());
        for (size_t i = 0; i < _actors->actors.size(); ++i) {
            const gp::Vec3& p = _actors->actors[i].transform.position;
            _actorPrevious[i] = simd_make_float3(p.x, p.y, p.z);
        }
    }
    _previousViewProjection = _viewProjection;
}

- (void)encodeUpscale:(id<MTLCommandBuffer>)commands target:(id<MTLTexture>)target {
    if (!_temporal) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:"stretch"];
        [encoder setRenderPipelineState:_stretchPipeline];
        [encoder setFragmentTexture:_ldr atIndex:0];
        [encoder setFragmentSamplerState:_postSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        return;
    }
#if TARGET_OS_SIMULATOR
    (void)commands;
    (void)target;
    _upscale = false;
#else
    if (!_scaler || _scaler.inputWidth != _ldr.width || _scaler.inputHeight != _ldr.height || _scaler.outputWidth != target.width ||
        _scaler.outputHeight != target.height) {
        MTLFXTemporalScalerDescriptor* descriptor = [[MTLFXTemporalScalerDescriptor alloc] init];
        descriptor.colorTextureFormat = _ldr.pixelFormat;
        descriptor.depthTextureFormat = _depthResolved.pixelFormat;
        descriptor.motionTextureFormat = _motion.pixelFormat;
        descriptor.outputTextureFormat = target.pixelFormat;
        descriptor.inputWidth = _ldr.width;
        descriptor.inputHeight = _ldr.height;
        descriptor.outputWidth = target.width;
        descriptor.outputHeight = target.height;
        descriptor.autoExposureEnabled = NO;
        _scaler = [descriptor newTemporalScalerWithDevice:_device];
        if (!_scaler) {
            NSLog(@"GothicPort: MetalFX temporal scaler unavailable");
            _upscale = false;
            return;
        }
        MTLTextureDescriptor* output = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:target.pixelFormat
                                                                                         width:target.width
                                                                                        height:target.height
                                                                                     mipmapped:NO];
        output.usage = _scaler.outputTextureUsage | MTLTextureUsageShaderRead;
        output.storageMode = MTLStorageModePrivate;
        _upscaled = [_device newTextureWithDescriptor:output];
        _historyReset = true;
        NSLog(@"GothicPort: MetalFX %lux%lu -> %lux%lu", (unsigned long)_ldr.width, (unsigned long)_ldr.height,
              (unsigned long)target.width, (unsigned long)target.height);
    }
    _scaler.colorTexture = _ldr;
    _scaler.depthTexture = _depthResolved;
    _scaler.motionTexture = _motion;
    _scaler.outputTexture = _upscaled;
    _scaler.jitterOffsetX = _jitter.x;
    _scaler.jitterOffsetY = _jitter.y;
    _scaler.motionVectorScaleX = float(_ldr.width);
    _scaler.motionVectorScaleY = float(_ldr.height);
    _scaler.depthReversed = YES;
    _scaler.reset = _historyReset;
    _historyReset = false;
    [_scaler encodeToCommandBuffer:commands];
#endif
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:"sharpen"];
    const simd_float4 params = simd_make_float4(kUpscaleSharpen, 0, 0, 0);
    [encoder setRenderPipelineState:_sharpenPipeline];
    [encoder setFragmentTexture:_upscaled atIndex:0];
    [encoder setFragmentBytes:&params length:sizeof(params) atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

- (void)encodeSunCascade:(int)k
                  matrix:(simd_float4x4)matrix
                   frame:(const FrameUniforms&)frame
                commands:(id<MTLCommandBuffer>)commands
                     now:(float)time {
    const Frustum frustum = make_frustum(matrix);
    id<MTLBuffer> instances = _shadowInstanceBuffers[_frameIndex];
    const auto count = static_cast<uint32_t>(_scene->instances.size());
    [self cullShadow:frustum ranges:_shadowRanges[k] draws:_shadowDraws[k] buffer:instances base:count * uint32_t(2 * k) animated:false];
    std::vector<uint32_t> none;
    [self cullShadow:frustum ranges:none draws:_shadowMoving[k] buffer:instances base:count * uint32_t(2 * k + 1) animated:true];
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = _shadowMap;
    pass.depthAttachment.slice = NSUInteger(k);
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:k == 0 ? "sun shadow near" : "sun shadow far"];
    FrameUniforms shadowFrame = frame;
    shadowFrame.view_projection = matrix;
    [encoder setVertexBytes:&shadowFrame length:sizeof(shadowFrame) atIndex:1];
    [encoder setFragmentBytes:&shadowFrame length:sizeof(shadowFrame) atIndex:1];
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    [encoder setDepthStencilState:_shadowDepth];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setDepthClipMode:MTLDepthClipModeClamp];
    [encoder setDepthBias:0.0f slopeScale:kShadowSlope clamp:0.0f];
    tPass.shadow = true;
    [self drawWorldRanges:_shadowRanges[k] encoder:encoder];
    [self drawObjects:_shadowDraws[k] pass:ObjectPass::Opaque encoder:encoder instanceBuffer:instances];
    [self drawObjects:_shadowMoving[k] pass:ObjectPass::Opaque encoder:encoder instanceBuffer:instances];
    [self drawActorsWithFrustum:frustum encoder:encoder boneBuffer:_shadowBoneBuffers[_frameIndex][k] time:time];
    tPass.shadow = false;
    [encoder endEncoding];
}

- (void)collectCasters:(const Frustum&)frustum
                  area:(const gp::Aabb&)area
               exclude:(simd_float3)light
                 world:(bool)world
                ranges:(std::vector<uint32_t>&)ranges
                 draws:(std::vector<ObjectDraw>&)draws
                buffer:(id<MTLBuffer>)buffer
                cursor:(uint32_t&)cursor {
    const gp::SceneGeometry& scene = *_scene;
    auto overlaps = [](const gp::Aabb& a, const gp::Aabb& b) {
        return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y &&
               a.min.z <= b.max.z && a.max.z >= b.min.z;
    };
    ranges.clear();
    for (const gp::WorldCell& cell : scene.cells) {
        if (!world) break;
        if (!overlaps(cell.bounds, area) || !intersects(frustum, cell.bounds)) continue;
        for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count; ++r) {
            const MaterialState& material = _materials[scene.world_ranges[r].material];
            if (material.blend == Blend::Opaque && !material.water) ranges.push_back(r);
        }
    }
    std::fill(_shadowCounts.begin(), _shadowCounts.end(), 0);
    std::vector<uint32_t> casters;
    for (uint32_t i = 0; i < scene.instances.size(); ++i) {
        const gp::Aabb& b = scene.instances[i].bounds;
        if (!overlaps(b, area) || !intersects(frustum, b)) continue;
        if (light.x > b.min.x - 15.0f && light.x < b.max.x + 15.0f && light.y > b.min.y - 15.0f &&
            light.y < b.max.y + 15.0f && light.z > b.min.z - 15.0f && light.z < b.max.z + 15.0f) {
            continue;
        }
        if (_assetMorph[scene.instances[i].asset] >= 0) continue;
        if (i < _instanceHidden.size() && _instanceHidden[i]) continue;
        casters.push_back(i);
        ++_shadowCounts[scene.instances[i].asset];
    }
    draws.clear();
    if (cursor + casters.size() > kPointInstanceCapacity) return;
    std::vector<uint32_t> start(_shadowCounts.size());
    uint32_t offset = cursor;
    for (uint32_t asset = 0; asset < _shadowCounts.size(); ++asset) {
        start[asset] = offset;
        if (_shadowCounts[asset] > 0) draws.push_back(ObjectDraw{asset, offset, _shadowCounts[asset]});
        offset += _shadowCounts[asset];
    }
    auto* destination = static_cast<InstanceData*>(buffer.contents);
    for (uint32_t i : casters) {
        InstanceData& data = destination[start[scene.instances[i].asset]++];
        data = _instanceData[i];
        data.fade.x = 1.0f;
    }
    cursor = offset;
}

- (id<MTLRenderCommandEncoder>)cubeFace:(id<MTLTexture>)target
                                   slice:(NSUInteger)slice
                                   clear:(bool)clear
                                  matrix:(simd_float4x4)matrix
                                   frame:(const FrameUniforms&)frame
                                commands:(id<MTLCommandBuffer>)commands
                                    name:(const char*)name {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = target;
    pass.depthAttachment.slice = slice;
    pass.depthAttachment.loadAction = clear ? MTLLoadActionClear : MTLLoadActionLoad;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:name];
    FrameUniforms faceFrame = frame;
    faceFrame.view_projection = matrix;
    [encoder setVertexBytes:&faceFrame length:sizeof(faceFrame) atIndex:1];
    [encoder setFragmentBytes:&faceFrame length:sizeof(faceFrame) atIndex:1];
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    [encoder setDepthStencilState:_shadowDepth];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setDepthBias:0.0f slopeScale:2.0f clamp:0.0f];
    return encoder;
}

- (void)renderCube:(id<MTLTexture>)target
             slice:(NSUInteger)base
            center:(simd_float3)center
             reach:(float)reach
               far:(float)far
             faces:(simd_float4x4*)faces
          commands:(id<MTLCommandBuffer>)commands
             frame:(const FrameUniforms&)frame {
    const simd_float3 directions[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const simd_float3 ups[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    gp::Aabb area;
    area.extend(gp::Vec3{center.x - reach, center.y - reach, center.z - reach});
    area.extend(gp::Vec3{center.x + reach, center.y + reach, center.z + reach});
    const float n = kPointShadowNear;
    const simd_float4x4 projection = simd_matrix(simd_make_float4(1.0f / kPointShadowSpread, 0, 0, 0),
                                                 simd_make_float4(0, 1.0f / kPointShadowSpread, 0, 0),
                                                 simd_make_float4(0, 0, far / (far - n), 1),
                                                 simd_make_float4(0, 0, -n * far / (far - n), 0));
    id<MTLBuffer> instances = _pointInstanceBuffers[_frameIndex];
    for (int face = 0; face < 6; ++face) {
        faces[face] = simd_mul(projection, look_to_lh(center, directions[face], ups[face]));
        [self collectCasters:make_frustum(faces[face])
                        area:area
                     exclude:center
                       world:true
                      ranges:_pointRanges
                       draws:_pointDraws
                      buffer:instances
                      cursor:_pointCursor];
        id<MTLRenderCommandEncoder> encoder = [self cubeFace:target slice:base + NSUInteger(face) clear:true matrix:faces[face] frame:frame commands:commands name:"flame shadows"];
        tPass.shadow = true;
        [self drawWorldRanges:_pointRanges encoder:encoder];
        [self drawObjects:_pointDraws pass:ObjectPass::Opaque encoder:encoder instanceBuffer:instances];
        tPass.shadow = false;
        [encoder endEncoding];
    }
}

- (void)encodeFlameCubes:(id<MTLCommandBuffer>)commands frame:(const FrameUniforms&)frame {
    _pointCursor = 0;
    if (!_flameCubes || _underwater) return;
    ++_flameFrame;
    int budget = kFlameBudget;
    for (uint32_t k = 0; k < _frameLights.count.x; ++k) {
        const uint32_t index = _frameLightIndex[k];
        if (index >= _staticLightCount) continue;
        const gp::LightInfo& info = _lightInfos[index];
        if (info.range < kPointMinRange) continue;
        int cube = -1;
        for (int c = 0; c < kFlameCubes; ++c) {
            if (_flameSlots[c].light == int32_t(index)) cube = c;
        }
        if (cube < 0) {
            if (budget <= 0 || _pointCursor > kPointInstanceCapacity * 3 / 4) continue;
            for (int c = 0; c < kFlameCubes; ++c) {
                if (_flameSlots[c].used == _flameFrame) continue;
                if (cube < 0 || _flameSlots[c].light < 0 || _flameSlots[c].used < _flameSlots[cube].used) cube = c;
                if (_flameSlots[c].light < 0) break;
            }
            if (cube < 0) continue;
            float scale = 1.0f;
            for (float v : info.range_scale) scale = std::max(scale, v);
            const gp::Vec3& p = _lightPositions[index];
            simd_float4x4 faces[6];
            [self renderCube:_flameCubes
                       slice:NSUInteger(cube * 6)
                      center:simd_make_float3(p.x, p.y, p.z)
                       reach:std::min(info.range * scale * 1.05f, kFlameFar)
                         far:kFlameFar
                       faces:faces
                    commands:commands
                       frame:frame];
            _flameSlots[cube].light = int32_t(index);
            --budget;
        }
        _flameSlots[cube].used = _flameFrame;
        _frameLights.color[k].w = float(16 + cube);
    }
}

- (void)encodePointShadows:(id<MTLCommandBuffer>)commands frame:(const FrameUniforms&)frame dt:(float)dt {
    _pointShadows = PointShadows{};
    _pointShadows.params = simd_make_float4(1.0f / float(kPointShadowSize), kPointShadowSpread, kPointShadowNear, 0);
    if (!_pointMap || _underwater) {
        for (auto& slot : _pointSlots) slot = PointSlot{};
        return;
    }
    std::vector<std::pair<float, uint32_t>> candidates;
    const simd_float3 ahead = simd_normalize([self forward]);
    auto behind = [&](simd_float3 q) {
        float penalty = simd_dot(q - _position, ahead) < 0.0f ? 1.0f : 0.0f;
        if (_collision && _collision->segment_hits(gp::Vec3{_position.x, _position.y, _position.z}, gp::Vec3{q.x, q.y, q.z})) {
            penalty += 0.5f;
        }
        return penalty;
    };
    for (uint32_t k = 0; k < _frameLights.count.x; ++k) {
        const uint32_t index = _frameLightIndex[k];
        if (index >= _lightHalos.size() || _lightHalos[index].w < 0.5f || _lightInfos[index].range < kPointMinRange) continue;
        const gp::Vec3& p = _lightPositions[index];
        const float d = simd_distance(simd_make_float3(p.x, p.y, p.z), _position);
        if (d < kPointShadowReach) {
            candidates.emplace_back(d / _lightInfos[index].range + behind(simd_make_float3(p.x, p.y, p.z)), index);
        }
    }
    const Frustum view = make_frustum(frame.view_projection);
    for (uint32_t i = 0; i < _roomLights.size(); ++i) {
        const RoomLight& room = _roomLights[i];
        const float range = gp::mean_light_range(room.light);
        if (room.daylight || range < kPointMinRange) continue;
        const simd_float3 p = simd_make_float3(room.position.x, room.position.y, room.position.z);
        const float d = simd_distance(p, _position);
        if (d >= kPointShadowReach) continue;
        gp::Aabb sphere;
        sphere.extend(gp::Vec3{p.x - range, p.y - range, p.z - range});
        sphere.extend(gp::Vec3{p.x + range, p.y + range, p.z + range});
        if (!intersects(view, sphere)) continue;
        candidates.emplace_back(d / range + behind(p), uint32_t(kBakedLightKey) + i);
    }
    std::sort(candidates.begin(), candidates.end());
    std::vector<uint32_t> desired;
    for (const PointSlot& slot : _pointSlots) {
        if (slot.light < 0) continue;
        for (size_t r = 0; r < candidates.size() && r < 3; ++r) {
            if (candidates[r].second != uint32_t(slot.light)) continue;
            const float second = candidates.size() > 1 ? candidates[1].first : candidates[0].first;
            if (r < 2 || candidates[r].first < second * 1.25f) desired.push_back(uint32_t(slot.light));
        }
    }
    for (const auto& [d, index] : candidates) {
        if (desired.size() >= size_t(kPointSlots)) break;
        if (std::find(desired.begin(), desired.end(), index) == desired.end()) desired.push_back(index);
    }
    const float step = std::clamp(dt / kPointShadowFade, 0.0f, 1.0f);
    for (PointSlot& slot : _pointSlots) {
        if (slot.light < 0) continue;
        const bool wanted = std::find(desired.begin(), desired.end(), uint32_t(slot.light)) != desired.end();
        slot.weight = std::clamp(slot.weight + (wanted ? step : -step), 0.0f, 1.0f);
        if (!wanted && slot.weight <= 0.0f) slot = PointSlot{};
    }
    for (PointSlot& slot : _pointSlots) {
        if (slot.light >= 0) continue;
        for (uint32_t index : desired) {
            bool taken = false;
            for (const PointSlot& other : _pointSlots) taken = taken || other.light == int32_t(index);
            if (taken) continue;
            slot = PointSlot{};
            slot.light = int32_t(index);
            if (slot.light >= kBakedLightKey) {
                const RoomLight& room = _roomLights[size_t(slot.light - kBakedLightKey)];
                const gp::Vec3 c = gp::mean_light_color(room.light);
                const float w = (kRoomDirect + kRoomAmbient) / 255.0f;
                slot.position = simd_make_float3(room.position.x, room.position.y, room.position.z);
                slot.range = gp::mean_light_range(room.light);
                slot.color = simd_make_float4(c.x * w, c.y * w, c.z * w, float(room.room));
            } else {
                const gp::LightInfo& info = _lightInfos[size_t(slot.light)];
                const gp::Vec3& q = _lightPositions[size_t(slot.light)];
                float scale = 1.0f;
                for (float v : info.range_scale) scale = std::max(scale, v);
                slot.position = simd_make_float3(q.x, q.y, q.z);
                slot.range = info.range * scale;
                slot.color = simd_make_float4(0, 0, 0, 0);
            }
            break;
        }
    }
    for (int s = 0; s < kPointSlots; ++s) {
        PointSlot& slot = _pointSlots[s];
        if (slot.light < 0 || slot.ready) continue;
        const float reach = slot.range * 1.05f;
        [self renderCube:_pointStatic
                   slice:NSUInteger(s * 6)
                  center:slot.position
                   reach:reach
                     far:reach
                   faces:slot.face
                commands:commands
                   frame:frame];
        slot.ready = true;
    }
    const uint32_t boneLimit = uint32_t(kPointActorCapacity * _bonesPerActor);
    uint32_t bones = 0;
    bool nearSlot[kPointSlots] = {};
    id<MTLBlitCommandEncoder> blit = nil;
    for (int s = 0; s < kPointSlots; ++s) {
        const PointSlot& slot = _pointSlots[s];
        if (slot.light < 0) continue;
        if (_actors) {
            for (const gp::Actor& actor : _actors->actors) {
                const gp::Vec3& a = actor.transform.position;
                const float dx = a.x - slot.position.x, dy = a.y + 90.0f - slot.position.y, dz = a.z - slot.position.z;
                const float reach = slot.range + 150.0f;
                if (dx * dx + dy * dy + dz * dz >= reach * reach) continue;
                nearSlot[s] = true;
                const uint32_t count = uint32_t(_pointShadows.params.w);
                if (count < 8) {
                    _pointShadows.actors[count] = simd_make_float4(a.x, a.y + 90.0f, a.z, 110.0f);
                    _pointShadows.params.w = float(count + 1);
                }
            }
        }
        if (!nearSlot[s] && slot.light >= kBakedLightKey) continue;
        if (!blit) blit = [commands blitCommandEncoder];
        [blit copyFromTexture:_pointStatic
                  sourceSlice:NSUInteger(s * 6)
                  sourceLevel:0
                    toTexture:_pointMap
             destinationSlice:NSUInteger(s * 6)
             destinationLevel:0
                   sliceCount:6
                   levelCount:1];
    }
    [blit endEncoding];
    for (int s = 0; s < kPointSlots; ++s) {
        PointSlot& slot = _pointSlots[s];
        if (slot.light < 0) continue;
        const simd_float3 p = slot.position;
        const bool near = nearSlot[s];
        if (!near && slot.light >= kBakedLightKey) continue;
        if (near) {
            for (int face = 0; face < 6; ++face) {
                id<MTLRenderCommandEncoder> encoder = [self cubeFace:_pointMap
                                                              slice:NSUInteger(s * 6 + face)
                                                              clear:false
                                                             matrix:slot.face[face]
                                                              frame:frame
                                                           commands:commands
                                                               name:"lamp shadows"];
                if (bones < boneLimit) {
                    tPass.shadow = true;
                    [encoder setRenderPipelineState:_shadowSkinnedPipeline];
                    bones = [self drawActorsWithFrustum:make_frustum(slot.face[face])
                                                encoder:encoder
                                             boneBuffer:_pointBoneBuffers[_frameIndex]
                                              firstBone:bones
                                              boneLimit:boneLimit];
                    tPass.shadow = false;
                }
                [encoder endEncoding];
            }
        }
        const float distance = simd_distance(p, _position);
        const float strength = slot.weight * (1.0f - smooth_step(kPointShadowReach * 0.7f, kPointShadowReach, distance));
        _pointShadows.strength[s] = strength;
        _pointShadows.light[s] = simd_make_float4(p, slot.range);
        _pointShadows.strength[2 + s] = slot.range * 1.05f;
        _pointShadows.color[s] = slot.color;
        for (uint32_t k = 0; k < _frameLights.count.x; ++k) {
            if (_frameLightIndex[k] == uint32_t(slot.light) && strength > 0.0f) _frameLights.color[k].w = float(s + 1);
        }
    }
}

- (void)drawActorsWithFrustum:(const Frustum&)frustum
                      encoder:(id<MTLRenderCommandEncoder>)encoder
                   boneBuffer:(id<MTLBuffer>)boneBuffer
                         time:(float)time {
    _visibleActors = 0;
    [self drawActorsWithFrustum:frustum encoder:encoder boneBuffer:boneBuffer firstBone:0 boneLimit:UINT32_MAX];
}

- (void)cacheActorCandidates {
    if (_actorCandidatesFrame == _frameNumber) return;
    _actorCandidatesFrame = _frameNumber;
    _actorCandidates.clear();
    for (uint32_t i = 0; i < _actors->actors.size(); ++i) {
        if (_actors->actors[i].hidden) continue;
        const gp::Vec3& p = _actors->actors[i].transform.position;
        ActorCandidate candidate;
        candidate.index = i;
        candidate.bounds.extend(gp::Vec3{p.x - 120, p.y - 20, p.z - 120});
        candidate.bounds.extend(gp::Vec3{p.x + 120, p.y + 220, p.z + 120});
        const gp::Vec3 offset{p.x - _position.x, p.y - _position.y, p.z - _position.z};
        candidate.alpha = gp::vob_render_alpha(gp::approx_length(offset), gp::vob_size_factor(candidate.bounds), 1.0f,
                                               _farClip, _vobFar, _gothic1);
        if (_heroMode && !_cutsceneOn && i == _heroActor) candidate.alpha *= 1.0f - _heroFaded;
        if (candidate.alpha > 0) _actorCandidates.push_back(candidate);
    }
}

- (void)cacheActorRows:(size_t)index {
    const gp::Actor& actor = _actors->actors[index];
    const gp::ActorAsset& asset = _actors->assets[actor.asset];
    const gp::Vec3& p = actor.transform.position;
    if (_actorRowsFrame.size() != _actors->actors.size()) {
        _actorRows.assign(_actors->actors.size(), {});
        _actorRowsFrame.assign(_actors->actors.size(), 0);
        _actorLevels.assign(_actors->actors.size(), {});
    }
    std::vector<simd_float4>& cached = _actorRows[index];
    std::vector<uint32_t>& levels = _actorLevels[index];
    if (_actorRowsFrame[index] != _frameNumber) {
        _actorRowsFrame[index] = _frameNumber;
        levels.assign(asset.mesh.lod_groups.size(), 0);
        if (_lodEnabled) {
            for (size_t g = 0; g < levels.size(); ++g) {
                const gp::SkinnedLodGroup& group = asset.mesh.lod_groups[g];
                const uint32_t count = gp::lod_vertex_count(group.shape, gp::lod_vertex_fraction(group.shape, p, _lodView));
                levels[g] = gp::select_lod(std::span<const gp::MeshLod>(asset.mesh.lods.data() + group.first_level, group.level_count),
                                           group.shape.vertices, count);
            }
        }
        const auto pose = gp::actor_pose(asset, actor);
        const auto& r = actor.transform.rotation;
        const gp::Vec3& k = actor.scale;
        gp::Matrix4 world;
        world.m = {r[0] * k.x, r[1] * k.y, r[2] * k.z, p.x, r[3] * k.x, r[4] * k.y, r[5] * k.z, p.y,
                   r[6] * k.x, r[7] * k.y, r[8] * k.z, p.z, 0,          0,          0,          1};
        cached.resize(std::min(pose.size(), _bonesPerActor) * 3);
        for (size_t node = 0; node * 3 < cached.size(); ++node) {
            const gp::Matrix4 m = world * pose[node];
            cached[node * 3] = simd_make_float4(m.m[0], m.m[1], m.m[2], m.m[3]);
            cached[node * 3 + 1] = simd_make_float4(m.m[4], m.m[5], m.m[6], m.m[7]);
            cached[node * 3 + 2] = simd_make_float4(m.m[8], m.m[9], m.m[10], m.m[11]);
        }
    }
}

- (void)prepareActorFrame {
    if (!_actors || _actors->actors.empty()) return;
    [self syncActorResources];
    _actorSyncFrame = _frameNumber;
    [self cacheActorCandidates];
    for (const ActorCandidate& candidate : _actorCandidates) {
        [self cacheActorRows:candidate.index];
        [self actorVertexBuffer:candidate.index];
    }
    if (_heldMorphBuffers.size() > kHeldMorphBuffers) _heldMorphBuffers.clear();
    for (const ActorCandidate& candidate : _actorCandidates) {
        for (const gp::HeldItem& held : _actors->actors[candidate.index].held) [self prepareHeldMorph:held];
    }
}

- (uint32_t)drawActorsWithFrustum:(const Frustum&)frustum
                          encoder:(id<MTLRenderCommandEncoder>)encoder
                       boneBuffer:(id<MTLBuffer>)boneBuffer
                        firstBone:(uint32_t)firstBone
                        boneLimit:(uint32_t)boneLimit {
    if (!_actors || _actors->actors.empty()) {
        return firstBone;
    }
    if (_actorSyncFrame != _frameNumber) [self syncActorResources];
    [encoder setRenderPipelineState:tPass.motion        ? _actorMotionPipeline
                                    : tPass.cube       ? _cubeSkinnedPipeline
                                    : tPass.shadow     ? _shadowSkinnedPipeline
                                    : tPass.reflection ? _reflectSkinnedPipeline
                                                      : _skinnedPipeline];
    bool fadingBound = false;
    [encoder setVertexBuffer:boneBuffer offset:0 atIndex:4];
    auto* rows = static_cast<simd_float4*>(boneBuffer.contents);
    uint32_t bone_offset = firstBone;
    [self cacheActorCandidates];
    for (const ActorCandidate& candidate : _actorCandidates) {
        if (!intersects(frustum, candidate.bounds)) continue;
        const gp::Actor& actor = _actors->actors[candidate.index];
        const gp::Vec3& p = actor.transform.position;
        const gp::Vec3 offset{p.x - _position.x, p.y - _position.y, p.z - _position.z};
        const float alpha = candidate.alpha;
        if (uint64_t(bone_offset) + _bonesPerActor > boneLimit) break;
        const gp::ActorAsset& asset = _actors->assets[actor.asset];
        const size_t index = candidate.index;
        [self cacheActorRows:index];
        const std::vector<simd_float4>& cached = _actorRows[index];
        const std::vector<uint32_t>& levels = _actorLevels[index];
        const std::vector<int32_t>& rangeGroup = _actorRangeGroup[actor.asset];
        auto actorRange = [&](size_t r_index, id<MTLBuffer> __strong& indices) -> const gp::DrawRange* {
            indices = _actorIndices[actor.asset];
            if (actor.hidden_node >= 0 && r_index < asset.mesh.nodes.size() && asset.mesh.nodes[r_index] == actor.hidden_node) {
                return nullptr;
            }
            const int32_t group = r_index < rangeGroup.size() ? rangeGroup[r_index] : -1;
            if (group < 0 || size_t(group) >= levels.size() || levels[size_t(group)] == 0) return &asset.mesh.ranges[r_index];
            const uint32_t level = levels[size_t(group)];
            if (level == gp::kLodHidden) return nullptr;
            const gp::SkinnedLodGroup& lod = asset.mesh.lod_groups[size_t(group)];
            indices = _actorLodIndices[actor.asset];
            const gp::DrawRange& range =
                asset.mesh.lod_ranges[asset.mesh.lods[lod.first_level + level - 1].first_range + (uint32_t(r_index) - lod.first_range)];
            return range.index_count > 0 ? &range : nullptr;
        };
        if (tPass.motion) {
            simd_float3 delta = simd_make_float3(0, 0, 0);
            if (index < _actorPrevious.size()) {
                delta = _actorPrevious[index] - simd_make_float3(p.x, p.y, p.z);
                if (simd_length(delta) > 300.0f) delta = simd_make_float3(0, 0, 0);
            }
            ActorUniforms uniforms{simd_make_uint4(bone_offset, fatness_bits(actor.fatness), 0, 0), simd_make_float4(0, 0, 0, 0),
                                   simd_make_float4(alpha, delta.x, delta.y, delta.z), simd_make_float4(0, 0, 0, 0)};
            [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:5];
            [encoder setVertexBuffer:[self actorVertexBuffer:index] offset:0 atIndex:0];
            for (size_t r_index = 0; r_index < asset.mesh.ranges.size(); ++r_index) {
                id<MTLBuffer> indices = nil;
                const gp::DrawRange* range = actorRange(r_index, indices);
                if (!range) continue;
                [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                    indexCount:range->index_count
                                     indexType:MTLIndexTypeUInt32
                                   indexBuffer:indices
                             indexBufferOffset:range->first_index * sizeof(uint32_t)
                         instanceCount:tPass.faces];
            }
            for (const gp::HeldItem& held : actor.held) {
                if (held.mesh < 0 || static_cast<size_t>(held.mesh) >= _heldVertices.size()) continue;
                const gp::HeldMesh& item = _actors->held_meshes[held.mesh];
                [encoder setVertexBuffer:[self heldVertexBuffer:held] offset:0 atIndex:0];
                for (const gp::DrawRange& range : item.mesh.ranges) {
                    [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                        indexCount:range.index_count
                                         indexType:MTLIndexTypeUInt32
                                       indexBuffer:_heldIndices[held.mesh]
                                 indexBufferOffset:range.first_index * sizeof(uint32_t)
                         instanceCount:tPass.faces];
                }
            }
            bone_offset += static_cast<uint32_t>(_bonesPerActor);
            continue;
        }
        std::memcpy(rows + size_t(bone_offset) * 3, cached.data(), cached.size() * sizeof(simd_float4));
        simd_float4 actorLight = light_color(actor.light);
        simd_float4 actorSun = simd_make_float4(0, 0, 0, 0);
        if (_sunModel && actorLight.w > 0.5f) {
            const simd_float4 sunlit = light_color(gp::restore_sunlight(actor.light, gp::Vec3{0, 1, 0}, _scene->baked_sun));
            const float w = _restore * (1.0f - smooth_step(kRestoreFade[0], kRestoreFade[1], gp::approx_length(offset)));
            simd_float4 base = simd_make_float4(simd_mix(actorLight.xyz, sunlit.xyz, simd_make_float3(w, w, w)), actorLight.w);
            actorSun = [self splitLight:base sunlit:sunlit up:true value:actorLight];
        } else if (_restore > 0 && !tPass.shadow && actorLight.w > 0.5f) {
            const float w = _restore * (1.0f - smooth_step(kRestoreFade[0], kRestoreFade[1], gp::approx_length(offset)));
            const simd_float4 sunlit = light_color(gp::restore_sunlight(actor.light, gp::Vec3{0, 1, 0}, _scene->baked_sun));
            actorLight = simd_make_float4(simd_mix(actorLight.xyz, sunlit.xyz, simd_make_float3(w, w, w)), actorLight.w);
        }
        ActorUniforms uniforms{simd_make_uint4(bone_offset, fatness_bits(actor.fatness), 0, 0), actorLight,
                               simd_make_float4(alpha, 0, 0, 0), actorSun};
        if (!tPass.shadow && !_deferred && (alpha < 1.0f) != fadingBound) {
            fadingBound = alpha < 1.0f;
            [encoder setRenderPipelineState:fadingBound ? _skinnedFadePipeline : _skinnedPipeline];
        }
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:5];
        [encoder setVertexBuffer:[self actorVertexBuffer:index] offset:0 atIndex:0];
        for (size_t r_index = 0; r_index < asset.mesh.ranges.size(); ++r_index) {
            id<MTLBuffer> indices = nil;
            const gp::DrawRange* drawn = actorRange(r_index, indices);
            if (!drawn) continue;
            const gp::DrawRange& range = *drawn;
            const uint32_t material = r_index < actor.materials.size() ? actor.materials[r_index] : 0;
            [self bindMaterial:_actorMaterialBase + material encoder:encoder];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:range.index_count
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:indices
                         indexBufferOffset:range.first_index * sizeof(uint32_t)
                         instanceCount:tPass.faces];
            ++_drawCalls;
            _drawnTriangles += range.index_count / 3;
        }
        for (const gp::HeldItem& held : actor.held) {
            if (held.mesh < 0 || static_cast<size_t>(held.mesh) >= _heldVertices.size()) {
                continue;
            }
            const gp::HeldMesh& item = _actors->held_meshes[held.mesh];
            [encoder setVertexBuffer:[self heldVertexBuffer:held] offset:0 atIndex:0];
            for (size_t r_index = 0; r_index < item.mesh.ranges.size(); ++r_index) {
                const gp::DrawRange& range = item.mesh.ranges[r_index];
                [self bindMaterial:_actorMaterialBase + item.materials[r_index] encoder:encoder];
                [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                    indexCount:range.index_count
                                     indexType:MTLIndexTypeUInt32
                                   indexBuffer:_heldIndices[held.mesh]
                             indexBufferOffset:range.first_index * sizeof(uint32_t)
                         instanceCount:tPass.faces];
                ++_drawCalls;
                _drawnTriangles += range.index_count / 3;
            }
        }
        bone_offset += static_cast<uint32_t>(_bonesPerActor);
        if (!tPass.shadow) ++_visibleActors;
    }
    if (boneLimit == UINT32_MAX) [self drawDropped:frustum encoder:encoder rows:rows];
    return bone_offset;
}

- (void)drawDropped:(const Frustum&)frustum encoder:(id<MTLRenderCommandEncoder>)encoder rows:(simd_float4*)rows {
    if (!_interaction || !_actors || !_vfs || tPass.motion) return;
    const std::vector<gp::DroppedItem>& dropped = _interaction->dropped();
    const auto base = static_cast<uint32_t>(_actors->actors.size() * _bonesPerActor);
    uint32_t slot = 0;
    if (_simulation) {
        for (const gp::NpcSimulation::Arrow& arrow : _simulation->arrows()) {
            if (slot >= kDroppedBones) break;
            const int32_t mesh = _actors->ensure_held_mesh(*_vfs, arrow.visual, 0);
            if (mesh < 0 || static_cast<size_t>(mesh) >= _heldVertices.size()) continue;
            const gp::Vec3& p = arrow.position;
            gp::Aabb bounds;
            bounds.extend(gp::Vec3{p.x - 80, p.y - 80, p.z - 80});
            bounds.extend(gp::Vec3{p.x + 80, p.y + 80, p.z + 80});
            if (!intersects(frustum, bounds)) continue;
            const gp::Vec3& d = arrow.direction;
            const float flat = std::sqrt(d.x * d.x + d.z * d.z);
            const simd_float3 at = simd_make_float3(d.x, d.y, d.z);
            const simd_float3 right = flat > 0.001f ? simd_make_float3(d.z / flat, 0, -d.x / flat) : simd_make_float3(1, 0, 0);
            const simd_float3 up = simd_cross(at, right);
            const uint32_t bone = base + slot;
            ++slot;
            rows[bone * 3] = simd_make_float4(right.x, up.x, at.x, p.x);
            rows[bone * 3 + 1] = simd_make_float4(right.y, up.y, at.y, p.y);
            rows[bone * 3 + 2] = simd_make_float4(right.z, up.z, at.z, p.z);
            uint32_t light = gp::kNeutralLight;
            if (_collision) _collision->sample(gp::Vec3{p.x, p.y + 20.0f, p.z}, 400.0f, light);
            const ActorUniforms uniforms{simd_make_uint4(bone, 0, 0, 0), light_color(light), simd_make_float4(arrow.alpha, 0, 0, 0),
                                         simd_make_float4(0, 0, 0, 0)};
            [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:5];
            const gp::HeldMesh& held = _actors->held_meshes[static_cast<size_t>(mesh)];
            [encoder setVertexBuffer:_heldVertices[static_cast<size_t>(mesh)] offset:0 atIndex:0];
            for (size_t r = 0; r < held.mesh.ranges.size(); ++r) {
                const gp::DrawRange& range = held.mesh.ranges[r];
                [self bindMaterial:_actorMaterialBase + held.materials[r] encoder:encoder];
                [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                    indexCount:range.index_count
                                     indexType:MTLIndexTypeUInt32
                                   indexBuffer:_heldIndices[static_cast<size_t>(mesh)]
                             indexBufferOffset:range.first_index * sizeof(uint32_t)];
                ++_drawCalls;
                _drawnTriangles += range.index_count / 3;
            }
        }
    }
    for (const gp::DroppedItem& item : dropped) {
        if (slot >= kDroppedBones) break;
        const int32_t mesh = _actors->ensure_held_mesh(*_vfs, item.visual, 0);
        if (mesh < 0 || static_cast<size_t>(mesh) >= _heldVertices.size()) continue;
        const gp::Vec3& p = item.position;
        gp::Aabb bounds;
        bounds.extend(gp::Vec3{p.x - 60, p.y - 60, p.z - 60});
        bounds.extend(gp::Vec3{p.x + 60, p.y + 60, p.z + 60});
        if (!intersects(frustum, bounds)) continue;
        const uint32_t bone = base + slot;
        ++slot;
        rows[bone * 3] = simd_make_float4(item.right.x, item.up.x, item.at.x, p.x);
        rows[bone * 3 + 1] = simd_make_float4(item.right.y, item.up.y, item.at.y, p.y);
        rows[bone * 3 + 2] = simd_make_float4(item.right.z, item.up.z, item.at.z, p.z);
        uint32_t light = gp::kNeutralLight;
        if (_collision) _collision->sample(gp::Vec3{p.x, p.y + 20.0f, p.z}, 400.0f, light);
        const uint32_t droppedVob = _interaction->dropped_vob(size_t(&item - dropped.data()));
        const float glow = _highlightKind == gp::FocusKind::Item && _highlightVob == droppedVob ? _highlight : 0.0f;
        const ActorUniforms uniforms{simd_make_uint4(bone, 0, 0, 0), light_color(light), simd_make_float4(1, glow, 0, 0),
                                     simd_make_float4(0, 0, 0, 0)};
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:5];
        const gp::HeldMesh& held = _actors->held_meshes[static_cast<size_t>(mesh)];
        [encoder setVertexBuffer:_heldVertices[static_cast<size_t>(mesh)] offset:0 atIndex:0];
        for (size_t r = 0; r < held.mesh.ranges.size(); ++r) {
            const gp::DrawRange& range = held.mesh.ranges[r];
            [self bindMaterial:_actorMaterialBase + held.materials[r] encoder:encoder];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:range.index_count
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:_heldIndices[static_cast<size_t>(mesh)]
                         indexBufferOffset:range.first_index * sizeof(uint32_t)];
            ++_drawCalls;
            _drawnTriangles += range.index_count / 3;
        }
    }
}

- (id<MTLBuffer>)bufferWithBytes:(const void*)bytes length:(size_t)length {
    if (length == 0) {
        return [_device newBufferWithLength:16 options:MTLResourceStorageModeShared];
    }
    return [_device newBufferWithBytes:bytes length:length options:MTLResourceStorageModeShared];
}

- (id<MTLBuffer>)bufferSharing:(const void*)bytes
                        length:(size_t)length
                         owner:(std::shared_ptr<const void>)owner {
#if TARGET_OS_SIMULATOR
    const bool shareable = false;
#else
    const bool shareable = true;
#endif
    if (!shareable || length == 0 || reinterpret_cast<uintptr_t>(bytes) % gp::kPageBytes != 0) {
        return [self bufferWithBytes:bytes length:length];
    }
    id<MTLBuffer> buffer = [_device newBufferWithBytesNoCopy:const_cast<void*>(bytes)
                                                      length:gp::page_bytes(length)
                                                     options:MTLResourceStorageModeShared
                                                 deallocator:^(void*, NSUInteger) {
                                                   (void)owner;
                                                 }];
    return buffer ?: [self bufferWithBytes:bytes length:length];
}

- (void)uploadSceneGeometry {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    const gp::TerrainLod& lod = scene->lod;
    const bool hasLod = !lod.coarse_first.empty() && lod.coarse_first.size() == scene->cells.size() &&
                        lod.fine_skirt_first.size() == scene->cells.size() && lod.coarse_skirt_first.size() == scene->cells.size();
    _drawRanges = scene->world_ranges;
    _rangeTerrain.assign(scene->world_ranges.size(), 0);
    [self setUpSectors:*scene];
    _cellCoarse.assign(scene->cells.size(), 0);
    _cellNeighbors.assign(scene->cells.size(), {});
    _lodDistance = -1.0f;
    _lodReady = hasLod;
    if (hasLod) {
        std::vector<gp::GeometryVertex> vertices;
        vertices.reserve(scene->world_vertices.size() + lod.vertices.size());
        vertices.insert(vertices.end(), scene->world_vertices.begin(), scene->world_vertices.end());
        vertices.insert(vertices.end(), lod.vertices.begin(), lod.vertices.end());
        std::vector<uint32_t> indices;
        indices.reserve(scene->world_indices.size() + lod.indices.size());
        indices.insert(indices.end(), scene->world_indices.begin(), scene->world_indices.end());
        const uint32_t vertexBase = static_cast<uint32_t>(scene->world_vertices.size());
        for (uint32_t index : lod.indices) indices.push_back(index + vertexBase);
        _worldVertices = [self bufferWithBytes:vertices.data() length:vertices.size() * sizeof(gp::GeometryVertex)];
        _worldIndices = [self bufferWithBytes:indices.data() length:indices.size() * sizeof(uint32_t)];
        const uint32_t indexBase = static_cast<uint32_t>(scene->world_indices.size());
        for (gp::DrawRange range : lod.ranges) {
            range.first_index += indexBase;
            _drawRanges.push_back(range);
        }
        for (size_t r = 0; r < scene->world_ranges.size(); ++r) {
            _rangeTerrain[r] = gp::lod_terrain(scene->materials[scene->world_ranges[r].material]) ? 1 : 0;
        }
        for (size_t a = 0; a < scene->cells.size(); ++a) {
            const gp::Aabb& ba = scene->cells[a].bounds;
            for (size_t b = a + 1; b < scene->cells.size(); ++b) {
                const gp::Aabb& bb = scene->cells[b].bounds;
                if (ba.max.x + 100.0f < bb.min.x || bb.max.x + 100.0f < ba.min.x || ba.max.z + 100.0f < bb.min.z ||
                    bb.max.z + 100.0f < ba.min.z) {
                    continue;
                }
                _cellNeighbors[a].push_back(uint32_t(b));
                _cellNeighbors[b].push_back(uint32_t(a));
            }
        }
        if (const char* distance = std::getenv("GP_LOD_DISTANCE")) _lodDistance = std::strtof(distance, nullptr) * 100.0f;
    } else {
        _worldVertices = [self bufferSharing:scene->world_vertices.data()
                                      length:scene->world_vertices.size() * sizeof(gp::GeometryVertex)
                                       owner:scene];
        _worldIndices = [self bufferSharing:scene->world_indices.data()
                                     length:scene->world_indices.size() * sizeof(uint32_t)
                                      owner:scene];
    }
    _assetVertices = [self bufferSharing:scene->asset_vertices.data()
                                  length:scene->asset_vertices.size() * sizeof(gp::GeometryVertex)
                                   owner:scene];
    _assetIndices = [self bufferSharing:scene->asset_indices.data()
                                 length:scene->asset_indices.size() * sizeof(uint32_t)
                                  owner:scene];
    _meshLodIndices = scene->mesh_lod_indices.empty()
                          ? nil
                          : [self bufferWithBytes:scene->mesh_lod_indices.data()
                                           length:scene->mesh_lod_indices.size() * sizeof(uint16_t)];
    _lodEnabled = _meshLodIndices != nil && !std::getenv("GP_NO_LOD");
    _lodModifier = gp::lod_strength_modifier(_sky.model_detail);
    _lodView = gp::LodView{};
    _assetSlot.assign(scene->assets.size(), 0);
    _slotAsset.clear();
    _slotLevel.clear();
    for (uint32_t a = 0; a < scene->assets.size(); ++a) {
        _assetSlot[a] = static_cast<uint32_t>(_slotAsset.size());
        for (uint32_t level = 0; level <= scene->assets[a].lod_count; ++level) {
            _slotAsset.push_back(a);
            _slotLevel.push_back(level);
        }
    }
    _instanceLevel.assign(scene->instances.size(), 0);
    _instanceBuckets.clear();
    {
        std::map<std::pair<int, int>, uint32_t> buckets;
        for (uint32_t i = 0; i < scene->instances.size(); ++i) {
            const gp::MeshInstance& instance = scene->instances[i];
            const gp::Vec3 p{instance.rows[3], instance.rows[7], instance.rows[11]};
            const auto key = std::make_pair(int(std::floor(p.x / gp::kWorldCellSize)), int(std::floor(p.z / gp::kWorldCellSize)));
            const auto [it, inserted] = buckets.try_emplace(key, uint32_t(_instanceBuckets.size()));
            if (inserted) _instanceBuckets.emplace_back();
            InstanceBucket& bucket = _instanceBuckets[it->second];
            bucket.bounds.extend(instance.bounds.min);
            bucket.bounds.extend(instance.bounds.max);
            bucket.positions.extend(p);
            bucket.size_factor = std::max(bucket.size_factor, instance.size_factor);
            bucket.far_scale = std::max(bucket.far_scale, instance.far_scale);
            bucket.instances.push_back(i);
        }
        _instanceBucketOf.assign(scene->instances.size(), 0);
        for (uint32_t b = 0; b < _instanceBuckets.size(); ++b) {
            for (uint32_t i : _instanceBuckets[b].instances) _instanceBucketOf[i] = b;
        }
    }

    _waterProbesBuilt = false;
    _waterProbes.clear();
    _probePending.clear();
    _probeCubes = nil;
    _rangeCell.assign(scene->world_ranges.size(), -1);
    for (uint32_t c = 0; c < scene->cells.size(); ++c) {
        const gp::WorldCell& cell = scene->cells[c];
        for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count && r < _rangeCell.size(); ++r) {
            _rangeCell[r] = int32_t(c);
        }
    }
    _rangeWater.assign(scene->world_ranges.size(), simd_make_float4(0, 0, 0, 0));
    _rangeWaterBox.assign(scene->world_ranges.size(), simd_make_float4(0, 0, 0, 0));
    for (size_t r = 0; r < scene->world_ranges.size(); ++r) {
        const gp::DrawRange& range = scene->world_ranges[r];
        float low = std::numeric_limits<float>::max();
        float high = -std::numeric_limits<float>::max();
        simd_float3 sum = simd_make_float3(0, 0, 0);
        for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
            const gp::GeometryVertex& v = scene->world_vertices[scene->world_indices[i]];
            low = std::min(low, v.position[1]);
            high = std::max(high, v.position[1]);
            sum += simd_make_float3(v.position[0], v.position[1], v.position[2]);
        }
        if (range.index_count > 0 && high - low < 10.0f) {
            const simd_float3 centre = sum / float(range.index_count);
            _rangeWater[r] = simd_make_float4(centre.x, (low + high) * 0.5f, centre.z, 1.0f);
            simd_float4 box = simd_make_float4(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                                               -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max());
            for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
                const gp::GeometryVertex& v = scene->world_vertices[scene->world_indices[i]];
                box = simd_make_float4(std::min(box.x, v.position[0]), std::min(box.y, v.position[2]),
                                       std::max(box.z, v.position[0]), std::max(box.w, v.position[2]));
            }
            _rangeWaterBox[r] = box;
        }
    }
}

- (void)buildInstanceData {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    _instanceData.resize(scene->instances.size());
    _instanceAlpha.resize(scene->instances.size());
    for (size_t i = 0; i < scene->instances.size(); ++i) {
        const gp::MeshInstance& instance = scene->instances[i];
        const auto& r = instance.rows;
        _instanceData[i] = InstanceData{simd_make_float4(r[0], r[1], r[2], r[3]), simd_make_float4(r[4], r[5], r[6], r[7]),
                                        simd_make_float4(r[8], r[9], r[10], r[11]), light_color(instance.light),
                                        simd_make_float4(0, 0, 0, 0), simd_make_float4(0, 0, 0, 0),
                                        simd_make_float4(1, 0, 0, 0), light_color(instance.sunlit)};
        const gp::Aabb& box = scene->assets[instance.asset].bounds;
        const gp::Vec3 size = box.extent();
        const uint8_t kind = plant_sway(scene->assets[instance.asset].name);
        if (kind != 0 || instance.wind_mode != 0) _instanceData[i].fade.w = kind == 3 ? 3.0f : kind == 2 ? 2.0f : 1.0f;
        const uint8_t plant = instance.wind_mode == 0 && _graphics.wind_sway ? kind : 0;
        if (instance.wind_mode != 0 || plant != 0) {
            auto inverse = [](float v) { return v > 0.001f ? 1.0f / v : 0.0f; };
            const float strength = plant == 1 ? std::clamp(size.y / 700.0f, 0.2f, 1.0f)
                                 : plant >= 2 ? std::clamp(size.y / 500.0f, 0.1f, 0.4f)
                                              : std::clamp(instance.wind_strength, 0.1f, 5.0f);
            _instanceData[i].wind_min = simd_make_float4(box.min.x, box.min.y, box.min.z, plant != 0 ? 3.0f : float(instance.wind_mode));
            _instanceData[i].wind_scale = simd_make_float4(inverse(size.x), inverse(size.y), inverse(size.z), strength);
        }
    }
    [self applyInstanceRooms];
}

- (void)applyInstanceRooms {
    if (_instanceRoomAll.size() != _instanceData.size()) return;
    for (size_t i = 0; i < _instanceData.size(); ++i) _instanceData[i].fade.y = float(_instanceRoomAll[i]);
}

- (void)buildGroundMist {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    _groundMap = nil;
    _ground = gp::GroundMap{};
    if (_graphics.ground_mist) {
        _ground = gp::build_ground_map(*scene);
        if (_ground.width > 0) {
            std::vector<uint16_t> halves(_ground.heights.size());
            for (size_t i = 0; i < halves.size(); ++i) {
                const float h = _ground.heights[i] >= gp::kNoGround ? kMistNoGround : _ground.heights[i];
                halves[i] = to_half(h);
            }
            MTLTextureDescriptor* map = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                                                                         width:_ground.width
                                                                                        height:_ground.height
                                                                                     mipmapped:NO];
            map.usage = MTLTextureUsageShaderRead;
            _groundMap = [_device newTextureWithDescriptor:map];
            [_groundMap replaceRegion:MTLRegionMake2D(0, 0, _ground.width, _ground.height)
                          mipmapLevel:0
                            withBytes:halves.data()
                          bytesPerRow:_ground.width * sizeof(uint16_t)];
        }
    }
}

- (void)buildRoofMap {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    _roofMap = nil;
    _roof = gp::GroundMap{};
    if (_graphics.wet_surfaces) {
        const double roofStart = CACurrentMediaTime();
        _roof = gp::build_roof_map(*scene);
        NSLog(@"GothicPort: roof map %ux%u in %.0f ms", _roof.width, _roof.height, (CACurrentMediaTime() - roofStart) * 1000.0);
        if (_roof.width > 0) {
            std::vector<uint16_t> halves(_roof.heights.size());
            for (size_t i = 0; i < halves.size(); ++i) halves[i] = to_half(std::max(_roof.heights[i], kMistNoGround));
            MTLTextureDescriptor* map = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                                                                         width:_roof.width
                                                                                        height:_roof.height
                                                                                     mipmapped:NO];
            map.usage = MTLTextureUsageShaderRead;
            _roofMap = [_device newTextureWithDescriptor:map];
            [_roofMap replaceRegion:MTLRegionMake2D(0, 0, _roof.width, _roof.height)
                        mipmapLevel:0
                          withBytes:halves.data()
                        bytesPerRow:_roof.width * sizeof(uint16_t)];
        }
    }
}

- (void)encodeWaterDepth {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    const std::shared_ptr<const gp::StaticLight> collision = _collision;
    if (_graphics.water && collision) {
        if (_worldVertices.contents == scene->world_vertices.data()) {
            bool lightmapped = false;
            for (const gp::DrawRange& range : scene->world_ranges) {
                if (range.material >= _materials.size() || !_materials[range.material].water) continue;
                for (uint32_t i = range.first_index; i < range.first_index + range.index_count && !lightmapped; ++i) {
                    lightmapped = scene->world_vertices[scene->world_indices[i]].lightmap_layer != gp::kNoLightmap;
                }
                if (lightmapped) break;
            }
            if (lightmapped) {
                _worldVertices = [self bufferWithBytes:scene->world_vertices.data()
                                                length:scene->world_vertices.size() * sizeof(gp::GeometryVertex)];
            }
        }
        auto* vertices = static_cast<gp::GeometryVertex*>(_worldVertices.contents);
        std::vector<uint8_t> done(scene->world_vertices.size(), 0);
        for (const gp::DrawRange& range : scene->world_ranges) {
            if (range.material >= _materials.size() || !_materials[range.material].water) continue;
            for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
                const uint32_t v = scene->world_indices[i];
                if (done[v]) continue;
                done[v] = 1;
                gp::GeometryVertex& vertex = vertices[v];
                const gp::Vec3 p{vertex.position[0], vertex.position[1], vertex.position[2]};
                gp::Vec3 hit;
                gp::Vec3 normal;
                float depth = 2000.0f;
                if (collision->trace(gp::Vec3{p.x, p.y + 200.0f, p.z}, gp::Vec3{p.x, p.y + 1.0f, p.z}, hit, normal)) {
                    depth = p.y - hit.y;
                } else if (collision->trace(gp::Vec3{p.x, p.y - 1.0f, p.z}, gp::Vec3{p.x, p.y - 2000.0f, p.z}, hit, normal)) {
                    depth = p.y - hit.y;
                }
                vertex.lightmap_uv[0] = static_cast<uint16_t>(std::clamp((depth + 200.0f) / 2200.0f, 0.0f, 1.0f) * 65535.0f + 0.5f);
            }
        }
    }
}

- (void)buildRooms {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    const std::shared_ptr<const gp::World> world = _world;
    _roomIndex = std::make_unique<gp::RoomIndex>(*scene);
    {
        const std::vector<gp::Opening> openings = gp::find_openings(world->mesh, *_roomIndex);
        uint32_t maxRoom = 0;
        for (const gp::Opening& opening : openings) maxRoom = std::max(maxRoom, opening.room);
        _roomOpenings.assign(maxRoom + 1, {});
        for (const gp::Opening& opening : openings) _roomOpenings[opening.room].push_back(opening);
        _instanceRoom.assign(scene->instances.size(), 0);
        _instanceRoomAll.assign(scene->instances.size(), 0);
        for (size_t i = 0; i < scene->instances.size(); ++i) {
            const gp::Aabb& b = scene->instances[i].bounds;
            const gp::Vec3 p{(b.min.x + b.max.x) * 0.5f, b.min.y + 40.0f, (b.min.z + b.max.z) * 0.5f};
            const uint32_t room = _roomIndex->room_at(p, 250.0f);
            if (room < _roomOpenings.size() && !_roomOpenings[room].empty()) _instanceRoom[i] = room;
            _instanceRoomAll[i] = room;
        }
        _roomBounds.assign(_roomOpenings.size(), gp::Aabb{});
        for (const gp::GeometryVertex& vertex : scene->world_vertices) {
            const uint32_t room = gp::vertex_room(vertex);
            if (room != 0 && room < _roomBounds.size()) {
                _roomBounds[room].extend(gp::Vec3{vertex.position[0], vertex.position[1], vertex.position[2]});
            }
        }
        _roomVisible.assign(_roomOpenings.size(), -1);
    }
    [self applyInstanceRooms];
}

- (void)buildInteriorLight {
    const std::shared_ptr<const gp::World> world = _world;
    _roomLights.clear();
    _spills.clear();
    if (!_roomIndex || !_effects) return;
    if (_graphics.interior_light) {
        const gp::RoomIndex& rooms = *_roomIndex;
        std::vector<gp::Vec3> lamps;
        for (const gp::Vob& vob : world->vobs) {
            const std::string visual = gp::to_upper_ascii(vob.visual);
            for (const char* word : {"LAMP", "CANDLE", "KERZE", "FIRE", "TORCH", "FACKEL", "LANTERN", "LATERNE", "CHANDELIER",
                                     "LEUCHTER", "KAMIN", "OFEN", "STOVE", "BRAZIER", "FEUER", "OVEN", "SMITH", "BRATPFANNE"}) {
                if (visual.find(word) != std::string::npos) {
                    lamps.push_back(vob.transform.position);
                    break;
                }
            }
        }
        auto lamp_near = [&](const gp::Vec3& p) {
            for (const gp::Vec3& lamp : lamps) {
                const float dx = lamp.x - p.x, dy = lamp.y - p.y, dz = lamp.z - p.z;
                if (dx * dx + dy * dy + dz * dz < kRoomFlameRadius * kRoomFlameRadius) return true;
            }
            return false;
        };
        for (const gp::Vob& vob : world->vobs) {
            if (!vob.light.present || !vob.light.is_static || !vob.light.turned_on || vob.light.range <= 0) continue;
            const uint32_t room = rooms.room_at(vob.transform.position, std::min(vob.light.range, 600.0f));
            gp::Vec3 flame;
            const bool fire = gp::flame_near(*_effects, vob.transform.position, kRoomFlameRadius, flame) || lamp_near(vob.transform.position);
            if (room != 0) _roomLights.push_back(RoomLight{vob.light, vob.transform.position, room, !fire});
        }
        std::vector<SpillSource> sources;
        auto add_dynamic = [&](const gp::LightInfo& light, const gp::Vec3& position, int group) {
            const uint32_t room = rooms.room_at(position, std::min(light.range, 600.0f));
            if (room != 0) sources.push_back(SpillSource{RoomLight{light, position, room, false}, group});
        };
        for (const gp::Vob& vob : world->vobs) {
            if (!vob.light.present || vob.light.is_static || !vob.light.turned_on || vob.light.range <= 0) continue;
            add_dynamic(vob.light, vob.transform.position, -1);
        }
        for (const gp::EffectLight& light : _effects->lights) add_dynamic(light.light, light.position, light.group);
        for (gp::Opening opening : gp::find_openings(world->mesh, rooms)) {
            float lit = 0;
            std::unordered_map<uint32_t, float> lightRooms;
            auto weigh = [&](const gp::Vec3& p, const gp::LightInfo& light, uint32_t room) {
                const gp::Vec3 d{p.x - opening.center.x, p.y - opening.center.y, p.z - opening.center.z};
                const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                if (distance > 600.0f || room == 0) return;
                const float w = (1.0f - distance / 600.0f) * (0.299f * light.color.x + 0.587f * light.color.y + 0.114f * light.color.z);
                const float along = d.x * opening.outward.x + d.y * opening.outward.y + d.z * opening.outward.z;
                if (std::fabs(along) < 30.0f) return;
                lit += along < 0 ? w : -w;
                if (along > 0) lightRooms[room] += w;
            };
            for (const RoomLight& light : _roomLights) weigh(light.position, light.light, light.room);
            for (const SpillSource& source : sources) weigh(source.light.position, source.light.light, source.light.room);
            if (lit < 0 && !lightRooms.empty()) {
                opening.outward = gp::Vec3{-opening.outward.x, -opening.outward.y, -opening.outward.z};
                opening.room = std::max_element(lightRooms.begin(), lightRooms.end(),
                                                [](const auto& a, const auto& b) { return a.second < b.second; })->first;
            }
            Spill spill;
            spill.opening = opening;
            spill.range = std::clamp(opening.size * 4.0f, 400.0f, 1600.0f);
            auto shade = [&](bool night) {
                return [&, night](const gp::Vec3& p, const gp::Vec3& baked) {
                    gp::Vec3 direct{0, 0, 0};
                    float fire = 0;
                    for (const RoomLight& light : _roomLights) {
                        if (light.room != opening.room || (night && light.daylight)) continue;
                        const gp::Vec3 d{light.position.x - p.x, light.position.y - p.y, light.position.z - p.z};
                        const float t = std::clamp(1.0f - std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) / light.light.range, 0.0f, 1.0f);
                        const float w = t * t * (3.0f - 2.0f * t) * 0.7f / 255.0f;
                        direct = gp::Vec3{direct.x + light.light.color.x * w, direct.y + light.light.color.y * w,
                                          direct.z + light.light.color.z * w};
                        if (!light.daylight) {
                            fire += w * (0.299f * light.light.color.x + 0.587f * light.light.color.y + 0.114f * light.light.color.z);
                        }
                    }
                    const float level = std::max(0.299f * baked.x + 0.587f * baked.y + 0.114f * baked.z, 0.01f);
                    const float keep = night ? std::clamp((fire + 0.05f) / level, 0.15f, 1.0f) : 1.0f;
                    return gp::Vec3{baked.x * kRoomAmbient * keep + direct.x * kRoomDirect,
                                    baked.y * kRoomAmbient * keep + direct.y * kRoomDirect,
                                    baked.z * kRoomAmbient * keep + direct.z * kRoomDirect};
                };
            };
            spill.baked = rooms.baked_light(world->mesh, opening, 500.0f, shade(false));
            spill.night = rooms.baked_light(world->mesh, opening, 500.0f, shade(true));
            for (const SpillSource& source : sources) {
                const RoomLight& light = source.light;
                const gp::Vec3 d{light.position.x - opening.center.x, light.position.y - opening.center.y,
                                 light.position.z - opening.center.z};
                const float reach = light.light.range;
                if (light.room == opening.room && d.x * d.x + d.y * d.y + d.z * d.z < reach * reach) {
                    spill.sources.push_back(source);
                }
            }
            std::vector<std::pair<float, SpillSource>> lamps;
            auto consider = [&](const SpillSource& source) {
                const RoomLight& light = source.light;
                if (light.room != opening.room || light.daylight) return;
                const gp::Vec3 d{light.position.x - opening.center.x, light.position.y - opening.center.y,
                                 light.position.z - opening.center.z};
                if (d.x * opening.outward.x + d.y * opening.outward.y + d.z * opening.outward.z >= 0) return;
                const float reach = light.light.range * kLampReach;
                const float t = 1.0f - std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) / reach;
                if (t <= 0) return;
                lamps.emplace_back(-t * (0.299f * light.light.color.x + 0.587f * light.light.color.y + 0.114f * light.light.color.z), source);
            };
            for (const SpillSource& source : sources) consider(source);
            for (const RoomLight& light : _roomLights) consider(SpillSource{light, -2});
            std::sort(lamps.begin(), lamps.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (size_t i = 0; i < lamps.size() && i < 2; ++i) spill.lamps.push_back(lamps[i].second);
            if (!spill.sources.empty() || !spill.lamps.empty() || spill.baked.x + spill.baked.y + spill.baked.z > 0.03f) {
                _spills.push_back(std::move(spill));
            }
        }
    }
}

- (void)applyInteriorInstanceLight {
    const std::shared_ptr<const gp::SceneGeometry> scene = _scene;
    if (_graphics.interior_light && !_roomLights.empty()) {
        const float scale = gp::kVertexLightScale / 255.0f;
        for (size_t i = 0; i < scene->instances.size(); ++i) {
            if (_instanceData[i].light.w > 0.5f) continue;
            const gp::Aabb& box = scene->instances[i].bounds;
            const gp::Vec3 center{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                                  (box.min.z + box.max.z) * 0.5f};
            simd_float3 direct = simd_make_float3(0, 0, 0);
            for (const RoomLight& light : _roomLights) {
                const float range = gp::mean_light_range(light.light);
                if (range <= 0) continue;
                const gp::Vec3 d{light.position.x - center.x, light.position.y - center.y, light.position.z - center.z};
                const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                if (distance >= range) continue;
                if (_collision && _collision->segment_hits(light.position, center)) continue;
                const float t = std::clamp(1.0f - distance / range, 0.0f, 1.0f);
                const float w = t * t * (3.0f - 2.0f * t) * scale;
                const gp::Vec3 color = gp::mean_light_color(light.light);
                direct += simd_make_float3(color.x, color.y, color.z) * w;
            }
            _instanceData[i].light.xyz = _instanceData[i].light.xyz * kRoomAmbient + direct * kRoomDirect;
            _instanceData[i].sunlit.xyz = _instanceData[i].sunlit.xyz * kRoomAmbient + direct * kRoomDirect;
        }
    }
}

- (void)bakeWorldLight {
    _bakedLayers = 0;
    if (_graphics.interior_light) {
        [self bakeLightmaps:*_world scene:*_scene];
    } else {
        [self uploadLightmaps:gp::uniform_lightmaps(_world->mesh.lightmap_images)];
    }
    [self bakeLightCubes:*_world];
    [self clearCubePool];
}

- (void)updateViewDistance {
    _sightScale = gp::sight_scale(_sky.sight_value) * _graphics.view_distance;
    _vobFarScale = gp::vob_far_scale(_sky.vob_far_clip_scale, _gothic1) * _graphics.view_distance;
}

- (void)setWorld:(std::shared_ptr<const gp::World>)world
           scene:(std::shared_ptr<const gp::SceneGeometry>)scene
          actors:(std::shared_ptr<gp::ActorScene>)actors
      simulation:(std::shared_ptr<gp::NpcSimulation>)simulation
         effects:(std::shared_ptr<const gp::EffectScene>)effects
       collision:(std::shared_ptr<const gp::StaticLight>)collision
             vfs:(std::shared_ptr<const gp::Vfs>)vfs
            name:(NSString*)name {
    const auto setupStart = std::chrono::steady_clock::now();
    [GameHaptics.shared heroHitpoints:0 maximum:0];
    _rain.reset();
    _collision = collision;
    _world = world;
    _focusStatic.clear();
    for (uint32_t v = 0; v < world->vobs.size(); ++v) {
        const gp::Vob& vob = world->vobs[v];
        gp::FocusKind kind = gp::FocusKind::None;
        if (vob.class_name.starts_with("oCItem")) {
            kind = gp::FocusKind::Item;
        } else if (vob.class_name.size() >= 5 && strncasecmp(vob.class_name.c_str(), "oCMob", 5) == 0 && !vob.visual.empty()) {
            if (!_interaction || _interaction->takes_focus(v)) kind = gp::FocusKind::Mob;
        }
        if (kind == gp::FocusKind::None) continue;
        _focusStatic.push_back(gp::focus_candidate(vob, kind, v));
    }
    _scene = scene;
    _vfs = vfs;
    _cameraEyeSet = false;
    _instanceHighlight.clear();
    _highlightList.clear();
    _highlightKind = gp::FocusKind::None;
    _highlightVob = UINT32_MAX;
    _highlight = 0;
    [self loadLabelFont];
    _worldName = [name copy];
    ++_generation;

    [self uploadSceneGeometry];
    [self buildInstanceData];
    for (auto& buffer : _instanceBuffers) {
        buffer = [_device newBufferWithLength:std::max<size_t>(1, scene->instances.size()) * sizeof(InstanceData)
                                      options:MTLResourceStorageModeShared];
    }
    for (auto& buffer : _shadowInstanceBuffers) {
        buffer = [_device newBufferWithLength:std::max<size_t>(1, scene->instances.size()) * 4 * sizeof(InstanceData)
                                      options:MTLResourceStorageModeShared];
    }
    _shadowCounts.assign(scene->assets.size(), 0);
    _assetCounts.assign(_slotAsset.size() * 2, 0);
    _morphPlayers.clear();
    _morphOffsets.clear();
    _morphRunning.clear();
    _morphOfVob.clear();
    _assetMorph.assign(scene->assets.size(), -1);
    uint32_t morphVertexCount = 0;
    for (size_t m = 0; m < scene->morph_assets.size(); ++m) {
        const gp::MorphAsset& morph = scene->morph_assets[m];
        _morphPlayers.emplace_back(morph.mesh->animations.front(), uint32_t(m + 1));
        _morphRunning.push_back(morph.start_on ? 1 : 0);
        _morphOfVob[morph.vob] = m;
        _morphOffsets.push_back(morphVertexCount);
        _assetMorph[morph.asset] = int32_t(m);
        morphVertexCount += uint32_t(morph.wedge_positions.size());
    }
    for (auto& buffer : _morphVertices) {
        buffer = [_device newBufferWithLength:std::max<size_t>(1, morphVertexCount) * sizeof(gp::GeometryVertex)
                                      options:MTLResourceStorageModeShared];
    }

    [self buildGroundMist];
    _bakedLayers = 0;
    _wet = gp::Wetness{};
    _weatherClock = -1;
    _flash = 0;
    _lightningNext = -1;
    _lightningStart = -1;
    _bolt.clear();
    [self buildRoofMap];

    std::unordered_map<std::string, uint32_t> slots;
    std::vector<std::string> names;
    _materials.clear();
    for (const gp::Material& material : scene->materials) {
        _materials.push_back(make_material_state(material, slots, names, *vfs));
    }
    [self encodeWaterDepth];
    _actors = actors;
    _simulation = simulation;
    _objects = simulation ? simulation->objects() : nullptr;
    _heroActor = simulation ? simulation->hero_actor() : gp::kNoHero;
    const bool freeCamera = std::getenv("GP_NO_HERO") || (std::getenv("GP_CAMERA") && !std::getenv("GP_HERO"));
    const bool heroNpc = simulation && simulation->population().hero < simulation->population().npcs.size();
    _heroMode = _heroActor < (actors ? actors->actors.size() : 0) && heroNpc && !freeCamera ? YES : NO;
    _hero.reset();
    _heroWorld.reset();
    _surfaceWorld.reset();
    if (_heroMode) {
        gp::Actor& actor = actors->actors[_heroActor];
        const gp::Npc& npc = simulation->population().npcs[simulation->population().hero];
        _hero = std::make_unique<gp::HeroController>(actors->assets[actor.asset], *vfs,
                                                     simulation->population().movement_of(npc), actor.scale);
        _surfaceWorld = std::make_shared<gp::StaticHeroWorld>(collision, simulation->objects());
        _heroWorld = std::make_shared<gp::ActorHeroWorld>(_surfaceWorld, actors, _heroActor, _hero->radius());
        _yaw = std::atan2(world->start.forward.x, world->start.forward.z);
        if (const char* at = std::getenv("GP_HERO_AT")) {
            float x = 0, y = 0, z = 0, yaw = _yaw * 180.0f / float(M_PI);
            if (std::sscanf(at, "%f %f %f %f", &x, &y, &z, &yaw) >= 3) {
                actor.transform.position = gp::Vec3{x, y, z};
                _yaw = yaw * kDegrees;
            }
        }
        _hero->place(actor, *_heroWorld, _yaw);
        if (const char* speed = std::getenv("GP_HERO_SPEED")) _heroSpeed = std::strtof(speed, nullptr);
        if (_heroSpeed <= 0) _heroSpeed = kHeroSpeed;
        _hero->set_speed_scale(_heroSpeed);
        simulation->set_hero(_hero.get(), _heroActor);
        __weak WorldRenderer* weakRenderer = self;
        simulation->set_hero_rebind([weakRenderer]() {
            WorldRenderer* renderer = weakRenderer;
            if (renderer) [renderer rebindHero];
        });
        simulation->set_hero_switch([weakRenderer](uint32_t actor) {
            WorldRenderer* renderer = weakRenderer;
            if (renderer) [renderer switchHeroTo:actor];
        });
        _pitch = (_camera.rot_offset_x - _camera.best_elevation) * kDegrees;
        _lookYaw = _yaw;
        _lookPitch = _pitch;
        _cameraEyeSet = false;
        [self updateCamera:1.0f];
    }
    const char* scale = std::getenv("GP_TIME_SCALE");
    _timeScale = scale ? std::strtof(scale, nullptr) : 14.4f;
    _actorVertices.clear();
    _actorIndices.clear();
    _actorLodIndices.clear();
    _actorRangeGroup.clear();
    _actorLevels.clear();
    _actorRowsFrame.clear();
    _actorCandidatesFrame = 0;
    _actorMaterialBase = static_cast<uint32_t>(_materials.size());
    for (const gp::Material& material : actors->materials) {
        _materials.push_back(make_material_state(material, slots, names, *vfs));
    }
    auto environment_slot = [&](const std::string& texture) {
        const std::string compiled = gp::compiled_texture_name(texture);
        if (!vfs->find(compiled)) return UINT32_MAX;
        const auto [it, inserted] = slots.try_emplace(compiled, static_cast<uint32_t>(names.size()));
        if (inserted) names.push_back(compiled);
        return it->second;
    };
    _environmentSlot = environment_slot(_sky.env_map);
    _shadowSlot = environment_slot("GRNDSHD.TGA");
    _ringSlot = environment_slot("WATERRING.TGA");
    _ringLift = 1.0f;
    for (const gp::Material& material : scene->materials) {
        if (material.group == gp::MaterialGroup::Water && material.wave_mode != 0 && material.wave_mode < 3) {
            _ringLift = std::max(_ringLift, material.wave_max_amplitude * 0.5f + 1.0f);
        }
    }
    _waterRings.clear();
    _ringStates.clear();
    _ringRandom = 0x9E3779B9u;
    _shadowSizes.assign(actors->actors.size(), simd_make_float2(-1, -1));
    _waterEnvironmentSlot = environment_slot(_sky.water_env_map);
    _waterNormalSlot = UINT32_MAX;
    _waterDetailSlot = UINT32_MAX;
    _waterRippleSlot = UINT32_MAX;
    _milkyWaySlot = UINT32_MAX;
    _starDustSlot = UINT32_MAX;
    _grainSlot = UINT32_MAX;
    if (_graphics.detail_texture) {
        const auto [it, inserted] = slots.try_emplace(gp::kDetailGrainTexture, static_cast<uint32_t>(names.size()));
        if (inserted) names.push_back(gp::kDetailGrainTexture);
        _grainSlot = it->second;
    }
    if (_graphics.enhanced_sky) {
        for (auto [name, slot] : {std::pair{gp::kMilkyWayTexture, &_milkyWaySlot}, std::pair{gp::kStarDustTexture, &_starDustSlot}}) {
            const auto [it, inserted] = slots.try_emplace(name, static_cast<uint32_t>(names.size()));
            if (inserted) names.push_back(name);
            *slot = it->second;
        }
    }
    if (_graphics.water) {
        for (auto [name, slot] : {std::pair{gp::kWaterNormalTexture, &_waterNormalSlot}, std::pair{gp::kWaterDetailTexture, &_waterDetailSlot},
                                  std::pair{gp::kWaterRippleTexture, &_waterRippleSlot}}) {
            const auto [it, inserted] = slots.try_emplace(name, static_cast<uint32_t>(names.size()));
            if (inserted) names.push_back(name);
            *slot = it->second;
        }
    }
    _bonesPerActor = 1;
    for (const gp::ActorAsset& asset : actors->assets) [self uploadActorAsset:asset];

    _visualFx.reset();
    _effects = effects;
    _simulator = std::make_unique<gp::ParticleSimulator>(*effects);
    [self setupVisualFx];
    _shootingStars.reset();
    _shootingStarVisible = false;
    if (effects->sky_pfx >= 0) {
        const gp::ParticleDef& def = effects->definitions[static_cast<size_t>(effects->sky_pfx)];
        _shootingStars = std::make_unique<gp::ShootingStars>(
            gp::ShootingStarParams{def.velocity, def.velocity_variance, def.life, def.life_variance});
    }
    _flareFades.clear();
    for (const gp::LensFlareFxDef& fx : effects->flare_fx) _flareFades.emplace_back(fx.flares.size(), 0.0f);
    _sunFlareFade = 0;
    _effectTextureSlots.clear();
    for (const std::string& texture : effects->textures) {
        const auto [it, inserted] = slots.try_emplace(texture, static_cast<uint32_t>(names.size()));
        if (inserted) {
            names.push_back(texture);
        }
        _effectTextureSlots.push_back(it->second);
    }
    [self allocateBoneBuffers:actors->actors.size()];
    for (auto& buffer : _pointBoneBuffers) {
        buffer = [_device newBufferWithLength:kPointActorCapacity * _bonesPerActor * 48 options:MTLResourceStorageModeShared];
    }
    for (auto& slot : _pointSlots) slot = PointSlot{};
    for (auto& slot : _flameSlots) slot = {};

    {
        auto sky_slot = [&](const std::string& texture) {
            const std::string compiled = gp::compiled_texture_name(texture);
            if (!vfs->find(compiled)) return UINT32_MAX;
            const auto [it, inserted] = slots.try_emplace(compiled, static_cast<uint32_t>(names.size()));
            if (inserted) names.push_back(compiled);
            return it->second;
        };
        const std::string world_name = name.UTF8String;
        _oldWorld = gp::to_upper_ascii(world_name).starts_with("OLDWORLD");
        for (int night = 0; night < 2; ++night) {
            for (int layer = 0; layer < 2; ++layer) {
                const int index = night * 2 + layer;
                const std::string prefix = sky_slot(gp::sky_layer_texture(world_name, night != 0, layer)) != UINT32_MAX ? world_name : "";
                int count = 0;
                for (int frame = 0; frame < gp::kSkyMaxTextureFrames; ++frame) {
                    const uint32_t slot = sky_slot(gp::sky_layer_texture(prefix, night != 0, layer, frame));
                    if (slot == UINT32_MAX) break;
                    _skyFrameSlots[index][frame] = slot;
                    ++count;
                }
                for (int frame = count; frame < gp::kSkyMaxTextureFrames; ++frame) _skyFrameSlots[index][frame] = UINT32_MAX;
                _skyFrameCounts[static_cast<size_t>(index)] = std::max(count, 1);
                _skySlots[index] = _skyFrameSlots[index][0];
            }
        }
        _skySlots[4] = sky_slot(_sky.sun);
        _skySlots[5] = sky_slot(_sky.moon);
        _rainSlots[0] = sky_slot("SKYRAIN.TGA");
        if (_rainSlots[0] == UINT32_MAX) _rainSlots[0] = sky_slot("SKYRAINDROP.TGA");
        _rainSlots[1] = sky_slot("SKYRAINSPLASH.TGA");
        _rainSlots[2] = sky_slot("SKYRAINCLOUDS.TGA");
        _rainSlots[3] = sky_slot("SNOW.TGA");
        _barrierSlot = UINT32_MAX;
        _barrierMesh = gp::BarrierMesh{};
        _barrierCycle = gp::BarrierCycle();
        _barrierThunder = gp::BarrierThunder();
        _boltSlot = UINT32_MAX;
        _glowSlot = UINT32_MAX;
        _boltVertexCount = 0;
        _glowVertexCount = 0;
        _barrierVisible = false;
        if (world->bsp_version == gp::kBspVersionGothic1 && gp::load_barrier_mesh(vfs->read("MAGICFRONTIER_OUT.MSH"), _barrierMesh)) {
            _barrierSlot = sky_slot("BARRIERE.TGA");
            _boltSlot = sky_slot("THUNDER_A0.TGA");
            _glowSlot = sky_slot("UNSUN5.TGA");
            for (auto& buffer : _boltBuffers) {
                buffer = [_device newBufferWithLength:size_t(gp::kBarrierBoltSlots) * (gp::kBarrierBoltSegments + 1) * 6 *
                                                      sizeof(gp::BarrierVertex)
                                              options:MTLResourceStorageModeShared];
            }
            for (auto& buffer : _barrierBuffers) {
                buffer = [_device newBufferWithLength:_barrierMesh.positions.size() * 2 * sizeof(gp::BarrierVertex)
                                              options:MTLResourceStorageModeShared];
            }
        }
        _rainEnabled = _sky.weather && gp::to_upper_ascii(world_name).find("DRAGONISLAND") == std::string::npos;
    }
    _domeReady = false;
    _atmStep = 0;
    if (_sky.sky_dome) {
        const char* names[4] = {"SKYDOME_LAYER1.MRM", "SKYDOME_LAYER2.MRM", "SKYDOME_LAYER3.MRM", "SKYDOME_COLORLAYER.MRM"};
        _domeReady = true;
        for (int i = 0; i < 4 && _domeReady; ++i) {
            gp::SkyDomeMesh mesh;
            if (!gp::load_sky_dome(vfs->read(names[i]), mesh, i == 3 ? gp::kSkyColorLayerDrop : 0.0f)) {
                _domeReady = false;
                break;
            }
            _domeVertices[i] = [self bufferWithBytes:mesh.vertices.data()
                                              length:mesh.vertices.size() * sizeof(gp::SkyDomeVertex)];
            _domeIndices[i] = [self bufferWithBytes:mesh.indices.data() length:mesh.indices.size() * sizeof(uint32_t)];
            _domeIndexCount[i] = static_cast<uint32_t>(mesh.indices.size());
            if (i < 3) {
                _domeUVMaps[i] = simd_make_float4(mesh.uv_map[0], mesh.uv_map[1], mesh.uv_map[3], mesh.uv_map[4]);
            }
        }
    }
    for (simd_float2& offset : _domeOffsets) offset = simd_make_float2(0, 0);
    _gothic1 = world->bsp_version == gp::kBspVersionGothic1;
    if (collision) {
        _rain = std::make_unique<gp::RainEffect>(*collision, gp::rain_params(_gothic1, _sky.wind, _sky.rain_wind_scale));
        _rain->set_snow(_weatherType == 0);
    }
    _wind = _gothic1 ? nullptr : std::make_unique<gp::GlobalWind>(_sky);
    _rainSchedule = gp::RainSchedule();
    _rainWeight = 0;
    _worldMinY = world->mesh.bbox_min.y;
    _worldMaxY = world->mesh.bbox_max.y;
    _zones = gp::collect_zones(world->vobs, _gothic1);
    [self updateViewDistance];
    _forcedUnderwater = std::getenv("GP_UNDERWATER") != nullptr;
    _underwater = _forcedUnderwater;
    _underwaterStartMs = -1;
    _specks.clear();
    _fovY = fov_y(_aspect);
    _viewAspect = 1;
    const char* rainOverride = std::getenv("GP_RAIN");
    _rainOverride = rainOverride ? std::clamp(std::strtof(rainOverride, nullptr), 0.0f, 1.0f) : -1.0f;
    const char* wetOverride = std::getenv("GP_WET");
    _wetOverride = wetOverride ? std::clamp(std::strtof(wetOverride, nullptr), 0.0f, 1.0f) : -1.0f;
    const char* lightningInterval = std::getenv("GP_LIGHTNING");
    _lightningInterval = lightningInterval ? std::max(std::strtof(lightningInterval, nullptr), 0.7f) : 0.0f;
    _lightningSeed = 0x2545F491u;
    _staticLightCount = 0;
    _lightInfos.clear();
    _lightPositions.clear();
    _lightGroups.clear();
    _lightOff.clear();
    _lightOfVob.clear();
    const auto roomsStart = std::chrono::steady_clock::now();
    [self buildRooms];
    [self buildInteriorLight];
    [self applyInteriorInstanceLight];
    const auto bakeStart = std::chrono::steady_clock::now();
    [self bakeWorldLight];
    const auto bakeEnd = std::chrono::steady_clock::now();
    for (size_t v = 0; v < world->vobs.size(); ++v) {
        const gp::Vob& vob = world->vobs[v];
        if (!vob.light.present || vob.light.is_static || vob.light.range <= 0) continue;
        _lightOfVob[int32_t(v)] = _lightInfos.size();
        _lightInfos.push_back(vob.light);
        _lightPositions.push_back(vob.transform.position);
        _lightGroups.push_back(-1);
        _lightOff.resize(_lightInfos.size(), 0);
        _lightOff.back() = vob.light.turned_on ? 0 : 1;
    }
    for (const gp::EffectLight& light : effects->lights) {
        _lightInfos.push_back(light.light);
        _lightPositions.push_back(light.position);
        _lightGroups.push_back(light.group);
    }
    _staticLightCount = _lightInfos.size();
    _heatSources.clear();
    for (const gp::Emitter& emitter : effects->emitters) {
        const gp::ParticleDef& def = effects->definitions[emitter.definition];
        if (!gp::is_flame_particle(def)) continue;
        const gp::Vec3& p = emitter.transform.position;
        const gp::FlameExtent extent = gp::flame_extent(def);
        const float height = std::clamp(extent.height, 1.0f, 400.0f);
        const float width = std::clamp(extent.width, 1.0f, 300.0f);
        const simd_float3 at = simd_make_float3(p.x, p.y, p.z);
        bool merged = false;
        for (HeatSource& source : _heatSources) {
            if (simd_distance(source.base, at) >= kHeatMerge) continue;
            source.height = std::max(source.height, height + p.y - source.base.y);
            source.width = std::max(source.width, width);
            merged = true;
            break;
        }
        if (!merged) _heatSources.push_back(HeatSource{at, height, width, emitter.group});
    }
    _lightHalos.clear();
    for (const gp::Vec3& p : _lightPositions) {
        gp::Vec3 flame;
        const bool found = gp::flame_near(*effects, p, gp::kHaloFlameRadius, flame);
        _lightHalos.push_back(simd_make_float4(flame.x, flame.y, flame.z, found ? 1.0f : 0.0f));
    }
    if (const char* time = std::getenv("GP_GAME_TIME")) {
        int hours = 10;
        int mins = 0;
        if (std::sscanf(time, "%d:%d", &hours, &mins) >= 1) _clockMinutes = float(hours * 60 + mins);
    }
    _textures.assign(names.size(), nil);
    _relief.assign(names.size(), nil);
    _textureCutout.assign(names.size(), 1);
    std::vector<uint8_t> reliefWanted(names.size(), 0);
    if (_graphics.normal_maps) {
        for (const MaterialState& state : _materials) {
            if (state.uniforms.relief.x > 0 && state.texture < reliefWanted.size()) reliefWanted[state.texture] = 1;
        }
    }
    _texturesLoaded = 0;
    _texturesDone = 0;
    _texturesWanted = 0;
    _textureSlots = slots;
    _textureNames = names;
    _actorMaterialCount = actors->materials.size();
    _heldVertices.clear();
    _heldIndices.clear();
    [self placeCamera];
    [self linkInteraction];
    [self loadTextures:names first:0 generation:_generation relief:reliefWanted];
    auto ms = [](auto a, auto b) { return int(std::chrono::duration<double, std::milli>(b - a).count()); };
    NSLog(@"GothicPort: setWorld ms: buffers %d, rooms and doors %d, bake %d, total %d", ms(setupStart, roomsStart),
          ms(roomsStart, bakeStart), ms(bakeStart, bakeEnd), ms(setupStart, std::chrono::steady_clock::now()));
}

- (void)setLightmapCache:(NSString*)path key:(uint64_t)key {
    _lightmapCachePath = path.length > 0 ? std::string(path.UTF8String) : std::string();
    _lightmapCacheKey = key;
}

- (void)bakeLightmaps:(const gp::World&)world scene:(const gp::SceneGeometry&)scene {
    std::vector<gp::BakeLight> lights;
    lights.reserve(_roomLights.size());
    for (const RoomLight& light : _roomLights) {
        lights.push_back(gp::BakeLight{light.position, gp::mean_light_color(light.light), gp::mean_light_range(light.light),
                                       light.room, light.daylight});
    }
    const auto start = std::chrono::steady_clock::now();
    gp::BakeOptions options;
    options.ambient = kRoomAmbient;
    options.direct = kRoomDirect;
    std::unique_ptr<gp::StaticLight> occluder;
    std::unique_ptr<gp::StaticCollision> objects;
    options.blocked = [&occluder, &objects](const gp::Vec3& from, const gp::Vec3& to) {
        return occluder->segment_hits(from, to) || objects->segment_hits(from, to, &to);
    };
    const uint64_t key = gp::bake_input_hash(lights, options, _lightmapCacheKey);
    gp::BakedLightmaps baked;
    const bool cached = !_lightmapCachePath.empty() && gp::read_lightmap_cache(_lightmapCachePath, key, baked);
    if (!cached) {
        occluder = std::make_unique<gp::StaticLight>(world.mesh, kBakeOcclusionCell);
        objects = std::make_unique<gp::StaticCollision>(_scene, kBakeOcclusionCell, true);
        baked = gp::bake_lightmaps(scene, gp::uniform_lightmaps(world.mesh.lightmap_images), lights, options);
        if (!_lightmapCachePath.empty() && baked.layers > 0) {
            auto written = std::make_shared<gp::BakedLightmaps>(baked);
            const std::string path = _lightmapCachePath;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
                std::string failure;
                if (!gp::write_lightmap_cache(path, key, *written, &failure)) NSLog(@"GothicPort: lightmap cache: %s", failure.c_str());
            });
        }
    }
    if (baked.layers == 0) {
        [self uploadLightmaps:gp::uniform_lightmaps(world.mesh.lightmap_images)];
        return;
    }
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG11B10Float
                                                                                          width:baked.width
                                                                                         height:baked.height
                                                                                      mipmapped:NO];
    descriptor.textureType = MTLTextureType2DArray;
    descriptor.arrayLength = baked.layers * 2;
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> array = [_device newTextureWithDescriptor:descriptor];
    if (!array) {
        [self uploadLightmaps:gp::uniform_lightmaps(world.mesh.lightmap_images)];
        return;
    }
    const size_t page = size_t(baked.width) * baked.height;
    for (uint32_t layer = 0; layer < baked.layers; ++layer) {
        for (uint32_t version = 0; version < 2; ++version) {
            const std::vector<uint32_t>& source = version == 0 ? baked.day : baked.night;
            [array replaceRegion:MTLRegionMake2D(0, 0, baked.width, baked.height)
                     mipmapLevel:0
                           slice:layer + version * baked.layers
                       withBytes:source.data() + page * layer
                     bytesPerRow:baked.width * 4
                   bytesPerImage:page * 4];
        }
    }
    _lightmaps = array;
    _bakedLayers = baked.layers;
    NSLog(@"GothicPort: %s %u lightmap pages, %zu texels, %zu light samples in %.0f ms", cached ? "cached" : "baked", baked.layers,
          baked.covered_texels, baked.light_samples,
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

- (void)uploadLightmaps:(const std::vector<gp::Image>&)images {
    if (images.empty()) {
        return;
    }
    const uint32_t width = images.front().width;
    const uint32_t height = images.front().height;
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:width
                                                                                         height:height
                                                                                      mipmapped:NO];
    descriptor.textureType = MTLTextureType2DArray;
    descriptor.arrayLength = images.size();
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> array = [_device newTextureWithDescriptor:descriptor];
    if (!array) {
        return;
    }
    for (NSUInteger slice = 0; slice < images.size(); ++slice) {
        const gp::Image& image = images[slice];
        if (image.width != width || image.height != height) {
            NSLog(@"GothicPort: lightmap %lu has unexpected size %ux%u", (unsigned long)slice, image.width, image.height);
            continue;
        }
        [array replaceRegion:MTLRegionMake2D(0, 0, width, height)
                 mipmapLevel:0
                       slice:slice
                   withBytes:image.rgba.data()
                 bytesPerRow:width * 4
               bytesPerImage:width * height * 4];
    }
    _lightmaps = array;
}

- (void)placeCamera {
    const gp::StartPoint& start = _world->start;
    if (start.found) {
        _position = simd_make_float3(start.position.x, start.position.y + 150.0f, start.position.z);
        _yaw = std::atan2(start.forward.x, start.forward.z);
    } else {
        const gp::Mesh& mesh = _world->mesh;
        _position = simd_make_float3((mesh.bbox_min.x + mesh.bbox_max.x) * 0.5f, mesh.bbox_max.y,
                                     (mesh.bbox_min.z + mesh.bbox_max.z) * 0.5f);
        _yaw = 0;
    }
    _pitch = -0.1f;

    NSString* override = NSProcessInfo.processInfo.environment[@"GP_CAMERA"];
    NSArray<NSString*>* parts = [override componentsSeparatedByString:@" "];
    if (parts.count == 5) {
        _position = simd_make_float3(parts[0].floatValue, parts[1].floatValue, parts[2].floatValue);
        _yaw = parts[3].floatValue;
        _pitch = parts[4].floatValue;
    }
    NSArray<NSString*>* move = [NSProcessInfo.processInfo.environment[@"GP_CAMERA_MOVE"] componentsSeparatedByString:@" "];
    _scriptMove = move.count == 2 ? simd_make_float2(move[0].floatValue, move[1].floatValue) : simd_make_float2(0, 0);
    NSArray<NSString*>* stick = [NSProcessInfo.processInfo.environment[@"GP_HERO_MOVE"] componentsSeparatedByString:@" "];
    _scriptStick = stick.count >= 2 ? simd_make_float3(stick[0].floatValue, stick[1].floatValue, 1) : simd_make_float3(0, 0, 0);
    _lookYaw = _yaw;
    _lookPitch = _pitch;
}

- (void)setHeroSpeed:(float)speed {
    _heroSpeed = speed > 0 ? speed : kHeroSpeed;
    if (_hero) _hero->set_speed_scale(_heroSpeed);
}

- (void)setCameraSetup:(const gp::CameraSetup&)setup {
    _camera = setup;
}

- (void)zoomCamera:(float)scale {
    if (scale <= 0.01f) return;
    _alignIdle = 0;
    _alignRate = 0;
    const float nearest = _camera.min_range;
    const float farthest = std::max(_camera.min_range, _camera.max_range);
    const float now = std::clamp(_camera.best_range + _cameraZoom, nearest, farthest);
    const float next = std::clamp(now / scale, nearest, farthest);
    _cameraZoom = next - _camera.best_range;
}

- (float)cameraZoom {
    return _cameraZoom;
}

- (void)setCameraZoom:(float)zoom {
    _cameraZoom = zoom;
}

- (void)setCameraModes:(const gp::CameraModes&)modes {
    _cameraModes = modes;
    self.headLook = simd_make_float2(0.5f, 0.5f);
    _cameraMode = "CAMMODNORMAL";
    const auto normal = _cameraModes.find(_cameraMode);
    if (normal != _cameraModes.end()) _camera = normal->second;
}

- (BOOL)firstPersonAllowed {
    if (!_hero) return NO;
    if (self.dontSwitchToThirdPerson) return YES;
    if (_hero->weapon() != gp::WeaponMode::None || (_interaction && _interaction->busy())) return NO;
    const gp::HeroState state = _hero->status().state;
    if (state == gp::HeroState::Dead || state == gp::HeroState::Unconscious || state == gp::HeroState::Swim ||
        state == gp::HeroState::Dive) {
        return NO;
    }
    return !(_lookKey && _moveInput.y < 0.0f);
}

- (BOOL)firstPerson {
    return _firstPerson;
}

- (void)toggleFirstPerson {
    if (_firstPerson) {
        _firstPerson = NO;
    } else if ([self firstPersonAllowed]) {
        _firstPerson = YES;
        _lookPitch = 0.0f;
    }
}

- (simd_float3)heroHeadPoint {
    const gp::Actor& actor = _actors->actors[_heroActor];
    const gp::Vec3& p = actor.transform.position;
    simd_float3 point = simd_make_float3(p.x, p.y + kHeadFallback, p.z);
    if (actor.asset >= _actors->assets.size()) return point;
    const gp::ActorAsset& asset = _actors->assets[actor.asset];
    const int head = asset.hierarchy.find("BIP01 HEAD");
    const auto pose = gp::actor_pose(asset, actor);
    if (head < 0 || size_t(head) >= pose.size()) return point;
    const gp::Vec3 h = pose[size_t(head)].translation();
    const gp::Vec3 s{h.x * actor.scale.x, h.y * actor.scale.y, h.z * actor.scale.z};
    const auto& r = actor.transform.rotation;
    return simd_make_float3(p.x + r[0] * s.x + r[1] * s.y + r[2] * s.z, p.y + r[3] * s.x + r[4] * s.y + r[5] * s.z,
                            p.z + r[6] * s.x + r[7] * s.y + r[8] * s.z);
}

- (void)placeFirstPerson {
    simd_float3 eye = [self heroHeadPoint];
    eye.y += kFirstPersonLift;
    const float heading = _hero->yaw();
    if (_moveInput.y < 0.0f && !self.heroStanding) {
        eye += simd_make_float3(std::sin(heading), 0, std::cos(heading)) * kFirstPersonAhead;
    }
    _position = eye;
    _cameraEye = eye;
    _yaw = heading;
    _pitch = -_lookPitch;
    _heroFaded = 1.0f;
}

- (std::string)wantedCameraMode {
    if (!_hero) return "CAMMODNORMAL";
    if (self.inventoryOpen) return "CAMMODINVENTORY";
    if (_firstPerson && [self firstPersonAllowed] && _cameraModes.find("CAMMODFIRSTPERSON") != _cameraModes.end()) {
        return "CAMMODFIRSTPERSON";
    }
    if (_lookKey) return self.heroStanding ? "CAMMODLOOK" : "CAMMODLOOKBACK";
    if (_interaction && _interaction->busy()) {
        const std::string scheme = _interaction->mob_scheme();
        if (!scheme.empty()) {
            const std::string mode = "CAMMODMOB" + gp::to_upper_ascii(scheme);
            return _cameraModes.find(mode) != _cameraModes.end() ? mode : "CAMMODMOBDEFAULT";
        }
    }
    const gp::HeroState state = _hero->status().state;
    switch (state) {
        case gp::HeroState::Swim:
            if (!_enhancedControls) {
                if (_stickHeld[0]) return "CAMMODRUN";
                return _hero->weapon() == gp::WeaponMode::Magic ? "CAMMODMAGIC" : "CAMMODNORMAL";
            }
            return "CAMMODSWIM";
        case gp::HeroState::Dive: return "CAMMODDIVE";
        case gp::HeroState::Dead:
        case gp::HeroState::Unconscious: return "CAMMODDEATH";
        case gp::HeroState::Hang: return "CAMMODCLIMB";
        default: break;
    }
    if (_hero->status().falling_flat) return "CAMMODFALL";
    const gp::WeaponMode weapon = _hero->weapon();
    const bool fighting = state == gp::HeroState::Attack || state == gp::HeroState::Parry;
    const bool ranged = weapon == gp::WeaponMode::Bow || weapon == gp::WeaponMode::Crossbow;
    if (ranged && (fighting || state == gp::HeroState::Aim)) return "CAMMODRANGED";
    if (fighting && weapon != gp::WeaponMode::None && weapon != gp::WeaponMode::Magic) return "CAMMODMELEE";
    const std::string rest = weapon == gp::WeaponMode::Magic ? "CAMMODMAGIC" : "CAMMODNORMAL";
    if (state == gp::HeroState::Move) return "CAMMODRUN";
    if (state == gp::HeroState::Backward || state == gp::HeroState::Strafe) {
        return _cameraMode == "CAMMODRUN" || _cameraMode == rest ? _cameraMode : rest;
    }
    return rest;
}

- (void)updateCameraMode {
    if (_cameraModes.empty()) return;
    std::string wanted = [self wantedCameraMode];
    if (_cameraModes.find(wanted) == _cameraModes.end()) wanted = "CAMMODNORMAL";
    if (wanted == _cameraMode) return;
    const auto next = _cameraModes.find(wanted);
    if (next == _cameraModes.end()) return;
    const auto keepsElevation = [](const std::string& mode) {
        return mode == "CAMMODNORMAL" || mode == "CAMMODRUN" || mode == "CAMMODMELEE";
    };
    const auto inWater = [](const std::string& mode) { return mode == "CAMMODSWIM" || mode == "CAMMODDIVE"; };
    if ((keepsElevation(_cameraMode) && keepsElevation(wanted)) || (_enhancedControls && inWater(_cameraMode) && inWater(wanted))) {
        _lookPitch += (next->second.rot_offset_x - _camera.rot_offset_x) * kDegrees;
    } else {
        _lookPitch = (next->second.rot_offset_x - next->second.best_elevation) * kDegrees;
    }
    _cameraAzimuth = next->second.best_azimuth * kDegrees;
    const bool mob = wanted.starts_with("CAMMODMOB");
    if (_enhancedControls && (next->second.best_azimuth != 0 || mob) && _hero) _lookYaw = _hero->yaw() + _cameraAzimuth;
    _camera = next->second;
    _cameraMode = wanted;
}

- (void)setHeroWeapons:(gp::WeaponMode)melee
                ranged:(gp::WeaponMode)ranged
           meleeVisual:(NSString*)meleeVisual
          rangedVisual:(NSString*)rangedVisual {
    if (_hero) _hero->set_weapons(melee, ranged);
    _heroMeleeMode = melee;
    _heroRangedMode = ranged;
    _meleeVisual = meleeVisual.length > 0 ? std::string(meleeVisual.UTF8String) : std::string();
    _rangedVisual = rangedVisual.length > 0 ? std::string(rangedVisual.UTF8String) : std::string();
    _heldWeapon = gp::WeaponMode::None;
}

- (void)updateHeroWeapon {
    if (!_hero || !_actors || _heroActor >= _actors->actors.size() || !_vfs) return;
    const gp::WeaponMode mode = _hero->weapon();
    gp::Actor& actor = _actors->actors[_heroActor];
    if (mode == _heldWeapon && actor.asset == _heldAsset) return;
    _heldWeapon = mode;
    _heldAsset = actor.asset;
    actor.held.erase(std::remove_if(actor.held.begin(), actor.held.end(), [](const gp::HeldItem& held) { return held.item < 0; }),
                     actor.held.end());
    actor.hidden_node = -1;
    const bool ranged = mode == gp::WeaponMode::Bow || mode == gp::WeaponMode::Crossbow;
    const bool melee = mode == gp::WeaponMode::Melee1H || mode == gp::WeaponMode::Melee2H;
    const std::string& visual = ranged ? _rangedVisual : _meleeVisual;
    if ((!ranged && !melee) || visual.empty()) return;
    const char* slot = mode == gp::WeaponMode::Bow ? "ZS_LEFTHAND" : "ZS_RIGHTHAND";
    const gp::ModelHierarchy& hierarchy = _actors->assets[actor.asset].hierarchy;
    const int node = hierarchy.find(slot);
    if (node < 0) return;
    const char* belt = mode == gp::WeaponMode::Melee2H ? "ZS_LONGSWORD"
                       : mode == gp::WeaponMode::Melee1H ? "ZS_SWORD"
                       : mode == gp::WeaponMode::Bow     ? "ZS_BOW"
                                                         : "ZS_CROSSBOW";
    actor.hidden_node = hierarchy.find(belt);
    const int32_t mesh = _actors->ensure_held_mesh(*_vfs, visual, node);
    if (mesh >= 0) actor.held.push_back(_actors->make_held(mesh, -1, slot));
}

- (void)setActorNpcs:(std::vector<size_t>)map {
    _actorNpcs = std::move(map);
}

- (gp::DaedalusInstance*)focusInstance {
    if (_focus.kind != gp::FocusKind::Npc || !_simulation) return nullptr;
    if (_focus.index >= _actorNpcs.size()) return nullptr;
    const gp::Population& population = _simulation->population();
    const size_t npc = _actorNpcs[_focus.index];
    if (npc >= population.npcs.size()) return nullptr;
    return population.npcs[npc].script_instance;
}

- (gp::SkyRecord)skyRecord {
    gp::SkyRecord record;
    record.valid = true;
    record.day = _rainSchedule.day();
    record.rain_start = _rainSchedule.window().start;
    record.rain_stop = _rainSchedule.window().stop;
    record.lightning = _rainSchedule.window().lightning;
    record.rains = _rainSchedule.rains();
    record.raining = _rainSchedule.raining();
    record.last_time = _rainSchedule.last_time();
    record.wet_ground = _wet.ground;
    record.wet_puddles = _wet.puddles;
    return record;
}

- (void)restoreSky:(const gp::SkyRecord&)record {
    if (!record.valid) return;
    _rainSchedule.restore(record.day, gp::RainWindow{record.rain_start, record.rain_stop, record.lightning}, record.rains,
                          record.raining, record.last_time);
    _wet.ground = record.wet_ground;
    _wet.puddles = record.wet_puddles;
}

- (void)setInteraction:(gp::Interaction*)interaction {
    _interaction = interaction;
    _instanceHidden.assign(_scene ? _scene->instances.size() : 0, 0);
    [self linkInteraction];
}

- (void)linkInteraction {
    _takenCursor = 0;
    if (!_interaction) return;
    __weak WorldRenderer* weakSelf = self;
    _interaction->set_downed([weakSelf](uint32_t actor) {
        WorldRenderer* strongSelf = weakSelf;
        return strongSelf ? [strongSelf actorDowned:actor] : false;
    });
    _interaction->set_swimming([weakSelf]() {
        WorldRenderer* strongSelf = weakSelf;
        return strongSelf ? [strongSelf heroSwimming] : false;
    });
    _interaction->set_actors(_actors.get(), _vfs.get());
    _interaction->set_surface(_surfaceWorld);
}

- (bool)heroSwimming {
    if (!_hero) return false;
    const gp::HeroState state = _hero->status().state;
    return state == gp::HeroState::Swim || state == gp::HeroState::Dive;
}

- (void)hideVob:(uint32_t)vob {
    if (!_scene || _scene->instance_vob.size() != _scene->instances.size()) return;
    if (_instanceHidden.size() != _scene->instances.size()) _instanceHidden.assign(_scene->instances.size(), 0);
    for (size_t i = 0; i < _scene->instance_vob.size(); ++i) {
        if (_scene->instance_vob[i] == vob) _instanceHidden[i] = 1;
    }
}

- (BOOL)dropItem:(int32_t)item unequippedOnly:(BOOL*)unequippedOnly {
    if (unequippedOnly) *unequippedOnly = NO;
    if (!_interaction) return NO;
    const gp::InventoryDrop result = _interaction->drop_from_inventory(item);
    if (unequippedOnly) *unequippedOnly = result == gp::InventoryDrop::Unequipped;
    return result != gp::InventoryDrop::Refused;
}

- (BOOL)useItem:(int32_t)item {
    if (!_interaction || _interaction->busy() || _pendingUse >= 0) return NO;
    if (!self.heroArmed && self.heroStanding) return _interaction->use_item(item) ? YES : NO;
    _pendingUse = item;
    if (self.heroArmed) _useRedraw = _hero->weapon();
    return YES;
}

- (void)advanceItemUse {
    if (!_interaction || !_hero) return;
    if (_pendingUse >= 0) {
        if (_hero->weapon() != gp::WeaponMode::None) {
            _heroHolster = YES;
            return;
        }
        if (!self.heroStanding) return;
        _interaction->use_item(_pendingUse);
        _pendingUse = -1;
        return;
    }
    if (_useRedraw == gp::WeaponMode::None || _interaction->using_item() || !self.heroStanding) return;
    switch (_useRedraw) {
        case gp::WeaponMode::Bow:
        case gp::WeaponMode::Crossbow: _heroDrawRanged = YES; break;
        case gp::WeaponMode::Magic: _heroDrawMagic = YES; break;
        default: _heroDrawMelee = YES; break;
    }
    _useRedraw = gp::WeaponMode::None;
}

- (NSString*)performAction {
    if (!_interaction) return nil;
    if (_interaction->busy()) {
        _interaction->leave();
        return nil;
    }
    if (_simulation && _simulation->mod_dive_take() && _hero && _hero->status().state == gp::HeroState::Dive &&
        _focus.kind == gp::FocusKind::Item && _actors && _heroActor < _actors->actors.size()) {
        const gp::ActionTarget item = _interaction->resolve(_focus);
        if (item.kind != gp::ActionKind::Take) return nil;
        _hero->script_animation(_actors->actors[_heroActor], "T_WATERTAKEITEM");
        _simulation->mod_dive_taken(item.name);
        gp::TakenItem taken;
        _interaction->take(item, &taken);
        return nil;
    }
    if (!self.heroStanding) return nil;
    const gp::ActionTarget target = _interaction->resolve(_focus);
    _pendingActive = false;
    if (_hero && _heroActor < (_actors ? _actors->actors.size() : 0)) {
        const gp::Approach way = _interaction->approach(target);
        if (way.needed) {
            const gp::Vec3& feet = _actors->actors[_heroActor].transform.position;
            gp::HeroWalk walk;
            walk.goal = way.goal;
            walk.sight = way.sight;
            walk.sight_needed = way.sight_needed;
            walk.stop_distance = way.stop;
            walk.face = way.face;
            walk.face_yaw = way.yaw;
            walk.face_goal = way.face_goal;
            walk.run = std::hypot(way.goal.x - feet.x, way.goal.z - feet.z) > kApproachRun;
            _hero->walk_to(walk);
            _pendingAction = target;
            _pendingActive = true;
            return nil;
        }
    }
    return [self runAction:target];
}

- (NSString*)runAction:(const gp::ActionTarget&)target {
    if (!_interaction) return nil;
    if (target.kind == gp::ActionKind::Plunder) {
        if (!_gothic1 && _simulation && _simulation->empty_body(target.index)) {
            return [GameAudio.shared speakReaction:@"PLAYER_PLUNDER_IS_EMPTY"];
        }
        if (_simulation && target.index < _actors->actors.size()) {
            const size_t agent = _simulation->nearest_agent(_actors->actors[target.index].transform.position);
            if (agent < _simulation->agent_count() && _simulation->downed(agent)) _plunderAgent = NSInteger(agent);
        }
        return nil;
    }
    if (target.kind == gp::ActionKind::Take) {
        gp::TakenItem taken;
        if (!_interaction->take(target, &taken)) return nil;
        return [NSString stringWithFormat:@"%s", taken.name.c_str()];
    }
    if (target.kind == gp::ActionKind::Use || target.kind == gp::ActionKind::Loot) {
        int32_t looted = 0;
        const gp::MobUseResult result = _interaction->use(target, &looted);
        if (target.kind == gp::ActionKind::Loot) {
            NSString* empty = looted > 0 ? nil : [GameAudio.shared speakReaction:@"PLAYER_PLUNDER_IS_EMPTY"];
            if (empty.length > 0) return empty;
            return [NSString stringWithFormat:@"%s %d", target.name.c_str(), looted];
        }
        if (result != gp::MobUseResult::Ok) {
            NSString* said = [GameAudio.shared speakReaction:@(gp::mob_result_script(result))];
            return said.length > 0 ? said : [NSString stringWithFormat:@"%s", gp::mob_result_name(result)];
        }
        return [NSString stringWithFormat:@"%s", target.name.c_str()];
    }
    return nil;
}

- (void)createWaveSimulation:(id<MTLLibrary>)library {
    id<MTLFunction> function = [library newFunctionWithName:@"water_wave_step"];
    if (!function) return;
    NSError* error = nil;
    _wavePipeline = [_device newComputePipelineStateWithFunction:function error:&error];
    if (!_wavePipeline) {
        NSLog(@"GothicPort: wave pipeline: %@", error);
        return;
    }
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float
                                                                                          width:kWaveSize
                                                                                         height:kWaveSize
                                                                                      mipmapped:NO];
    descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    descriptor.storageMode = MTLStorageModeShared;
    const std::vector<uint16_t> zero(size_t(kWaveSize) * kWaveSize, 0);
    for (int i = 0; i < 3; ++i) {
        _waveTextures[i] = [_device newTextureWithDescriptor:descriptor];
        [_waveTextures[i] replaceRegion:MTLRegionMake2D(0, 0, kWaveSize, kWaveSize)
                            mipmapLevel:0
                              withBytes:zero.data()
                            bytesPerRow:kWaveSize * sizeof(uint16_t)];
        _waveOrigins[i] = simd_make_int2(0, 0);
    }
    _waveCurrent = 0;
    _waveAccum = 0;
}

- (void)encodeWaves:(id<MTLCommandBuffer>)commands dt:(float)dt {
    if (!_wavePipeline || !_waveTextures[0] || _worldHeld) return;
    simd_float3 center = _position;
    if (_hero && _actors && _heroActor < _actors->actors.size()) {
        const gp::Vec3& p = _actors->actors[_heroActor].transform.position;
        center = simd_make_float3(p.x, p.y, p.z);
    }
    const simd_int2 origin = simd_make_int2(int(std::floor(center.x / kWaveCell)) - kWaveSize / 2,
                                            int(std::floor(center.z / kWaveCell)) - kWaveSize / 2);
    _waveAccum = std::min(_waveAccum + dt, kWaveStep * float(kWaveMaxSteps));
    struct Step {
        simd_float2 origin;
        float cell;
        float damping;
        simd_int2 shift_current;
        simd_int2 shift_previous;
        float speed;
        uint32_t count;
        simd_float2 pad;
        simd_float4 sources[16];
    };
    while (_waveAccum >= kWaveStep) {
        _waveAccum -= kWaveStep;
        const int current = _waveCurrent;
        const int previous = (_waveCurrent + 2) % 3;
        const int next = (_waveCurrent + 1) % 3;
        Step step{};
        step.origin = simd_make_float2(float(origin.x) * kWaveCell, float(origin.y) * kWaveCell);
        step.cell = kWaveCell;
        step.damping = kWaveDamping;
        step.shift_current = origin - _waveOrigins[current];
        step.shift_previous = origin - _waveOrigins[previous];
        step.speed = kWaveSpeed;
        step.count = uint32_t(std::min<size_t>(_waveSources.size(), 16));
        for (uint32_t i = 0; i < step.count; ++i) step.sources[i] = _waveSources[i];
        id<MTLComputeCommandEncoder> compute = [commands computeCommandEncoder];
        [compute setComputePipelineState:_wavePipeline];
        [compute setTexture:_waveTextures[current] atIndex:0];
        [compute setTexture:_waveTextures[previous] atIndex:1];
        [compute setTexture:_waveTextures[next] atIndex:2];
        [compute setBytes:&step length:sizeof(step) atIndex:0];
        [compute dispatchThreadgroups:MTLSizeMake(kWaveSize / 16, kWaveSize / 16, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
        [compute endEncoding];
        _waveOrigins[next] = origin;
        _waveCurrent = next;
        for (simd_float4& source : _waveSources) {
            if (source.w > kWaveImpulse * 2.0f) source.w = 0;
        }
    }
}

- (BOOL)heroFalling {
    if (!_hero) return NO;
    const gp::HeroState state = _hero->status().state;
    return state == gp::HeroState::Fall || state == gp::HeroState::Jump;
}

- (const gp::ActorScene*)actorScene {
    return _actors.get();
}

- (void)setTriggers:(std::shared_ptr<gp::WorldTriggers>)triggers {
    _triggers = std::move(triggers);
}

- (void)restoreCutsceneCamera {
    if (!_cutsceneOn) return;
    _position = _cutsceneSaved;
    _yaw = _cutsceneSavedYaw;
    _pitch = _cutsceneSavedPitch;
    _cutsceneOn = false;
}

- (void)applyCutsceneCamera {
    gp::CameraPose pose;
    if (!_triggers || !_triggers->cutscene_camera(pose)) {
        _cutsceneFrozen = false;
        return;
    }
    _cutsceneSaved = _position;
    _cutsceneSavedYaw = _yaw;
    _cutsceneSavedPitch = _pitch;
    _cutsceneOn = true;
    _cutsceneFrozen = !pose.player_movable;
    const gp::Vec3 at = pose.forward();
    const gp::Vec3 up = pose.up();
    _position = simd_make_float3(pose.position.x, pose.position.y, pose.position.z);
    _yaw = std::atan2(at.x, at.z);
    _pitch = std::asin(std::clamp(at.y, -1.0f, 1.0f));
    _cutsceneUp = simd_make_float3(up.x, up.y, up.z);
    _cutsceneFov = pose.fov_scale;
}

- (void)updateTriggers:(float)dt {
    gp::CameraPose game;
    const simd_float3 ahead = [self forward];
    game.position = gp::Vec3{_position.x, _position.y, _position.z};
    const simd_float3 right = simd_normalize(simd_cross(simd_make_float3(0, 1, 0), ahead));
    const simd_float3 up = simd_cross(ahead, right);
    game.rotation = {right.x, up.x, ahead.x, right.y, up.y, ahead.y, right.z, up.z, ahead.z};
    _triggers->set_game_camera(game);
    _triggers->update(dt);
    if (!_scene) return;
    const gp::SceneGeometry& scene = *_scene;
    for (uint32_t i : _triggers->moved_instances()) {
        if (i >= scene.instances.size() || i >= _instanceData.size()) continue;
        const auto& r = scene.instances[i].rows;
        _instanceData[i].row0 = simd_make_float4(r[0], r[1], r[2], r[3]);
        _instanceData[i].row1 = simd_make_float4(r[4], r[5], r[6], r[7]);
        _instanceData[i].row2 = simd_make_float4(r[8], r[9], r[10], r[11]);
        if (i < _instanceBucketOf.size() && _instanceBucketOf[i] < _instanceBuckets.size()) {
            InstanceBucket& bucket = _instanceBuckets[_instanceBucketOf[i]];
            bucket.bounds.extend(scene.instances[i].bounds.min);
            bucket.bounds.extend(scene.instances[i].bounds.max);
            bucket.positions.extend(gp::Vec3{r[3], r[7], r[11]});
        }
    }
    _triggers->clear_moved();
}

- (void)triggerEffectVob:(int32_t)vob on:(BOOL)on {
    if (_simulator) _simulator->set_vob_output(vob, on);
    const auto morph = _morphOfVob.find(uint32_t(vob));
    if (on && morph != _morphOfVob.end() && morph->second < _morphRunning.size()) {
        _morphRunning[morph->second] = 1;
        _morphPlayers[morph->second].restart();
    }
    const auto light = _lightOfVob.find(vob);
    if (light != _lightOfVob.end() && light->second < _lightOff.size()) _lightOff[light->second] = on ? 0 : 1;
}

- (void)addTremorAt:(simd_float3)position
      radiusSquared:(float)radiusSquared
       milliseconds:(float)milliseconds
          amplitude:(simd_float3)amplitude {
    const float distance = simd_distance_squared(_position, position);
    if (radiusSquared <= 0 || distance >= radiusSquared || milliseconds <= 0) return;
    const float share = 1.0f - distance / radiusSquared;
    const simd_float3 wanted = amplitude * share;
    if (_tremorIntensity <= 0) {
        _tremorAmplitude = wanted;
        _tremorIntensity = 1.0f;
        _tremorRate = 1.0f / milliseconds;
    } else {
        _tremorAmplitude = simd_max(_tremorAmplitude, wanted);
        _tremorIntensity = (_tremorIntensity + 1.0f) * 0.5f;
        _tremorRate = std::max(_tremorRate, 1.0f / milliseconds);
    }
}

- (void)stepTremor:(float)dt {
    _tremorOffset = simd_make_float3(0, 0, 0);
    if (_tremorIntensity <= 0) return;
    auto unit = []() { return float(arc4random_uniform(20001)) / 10000.0f - 1.0f; };
    const float x = unit();
    const float z = unit();
    const float y = _tremorUp ? (unit() + 1.0f) * 0.5f : -(unit() + 1.0f) * 0.5f;
    _tremorUp = !_tremorUp;
    _tremorOffset = simd_make_float3(x, y, z) * _tremorAmplitude * _tremorIntensity;
    _tremorIntensity = std::max(0.0f, _tremorIntensity - dt * 1000.0f * _tremorRate);
}

- (void)tapFight:(HeroFightTap)tap {
    const int index = static_cast<int>(tap);
    if (index < 0 || index > 3) return;
    if (tap == HeroFightTapForward && _simulation && _hero && _focus.kind == gp::FocusKind::Npc &&
        _focus.index < _actors->actors.size() && _hero->speed() < kFinishStill &&
        _simulation->hero_finish(uint32_t(_focus.index))) {
        return;
    }
    _tapUntil[index] = CACurrentMediaTime() + kTapHold;
}

- (void)pressAttack {
    _tapUntil[0] = CACurrentMediaTime() + kTapHold;
}

- (void)finishApproach {
    if (!_pendingActive || !_hero) return;
    const gp::HeroStatus& status = _hero->status();
    if (status.arrived) {
        _pendingActive = false;
        if (_interaction) {
            _interaction->set_user_position(_actors->actors[_heroActor].transform.position);
            [self runAction:_pendingAction];
        }
    } else if (status.stuck || !_hero->walking()) {
        _pendingActive = false;
        if (status.stuck && _interaction) {
            _interaction->set_user_position(_actors->actors[_heroActor].transform.position);
            [self runAction:_pendingAction];
        }
    }
}

- (void)setFocusSetup:(const gp::FocusSetup&)setup {
    _focusSetup = setup;
}

- (NSString*)focusName {
    return _focusName;
}

- (NSInteger)plunderAgent {
    return _plunderAgent;
}

- (void)closePlunder {
    _plunderAgent = -1;
}

- (void)holsterHero {
    _heroHolster = YES;
}

- (BOOL)playHeroAnimation:(NSString*)name {
    if (!_hero || !_actors || _heroActor >= _actors->actors.size() || name.length == 0) return NO;
    return _hero->script_animation(_actors->actors[_heroActor], name.UTF8String) ? YES : NO;
}

- (float)heroYaw {
    return _hero ? _hero->yaw() : 0.0f;
}

- (BOOL)gothic1 {
    return _gothic1 ? YES : NO;
}

- (float)stealRange {
    return _focusSetup.npc.range_far;
}

- (NSInteger)focusAgent {
    return _focusAgent;
}

- (BOOL)focusActionable {
    if (_focus.kind == gp::FocusKind::None) return NO;
    if (_focus.kind == gp::FocusKind::Npc) return YES;
    return _interaction && _interaction->resolve(_focus).kind != gp::ActionKind::None ? YES : NO;
}

- (bool)actorDowned:(uint32_t)actor {
    if (!_actors || !_simulation || actor >= _actors->actors.size() || actor == _heroActor) return false;
    const size_t agent = _simulation->nearest_agent(_actors->actors[actor].transform.position);
    return agent < _simulation->agent_count() && _simulation->downed(agent);
}

- (bool)targetAlive:(uint32_t)actor {
    if (!_actors || actor >= _actors->actors.size() || actor == _heroActor) return false;
    if (!_simulation) return true;
    const size_t agent = _simulation->nearest_agent(_actors->actors[actor].transform.position);
    return agent < _simulation->agent_count() && !_simulation->dead(agent);
}

- (void)setCombatFocusMelee:(const gp::FocusSetup&)melee ranged:(const gp::FocusSetup&)ranged magic:(const gp::FocusSetup&)magic {
    _focusMelee = melee;
    _focusRanged = ranged;
    _focusMagic = magic;
    _focusCombat = true;
}

- (const gp::FocusSetup&)activeFocusSetup {
    if (!_hero || !_focusCombat) return _focusSetup;
    switch (_hero->weapon()) {
        case gp::WeaponMode::Fist:
        case gp::WeaponMode::Melee1H:
        case gp::WeaponMode::Melee2H: return _focusMelee;
        case gp::WeaponMode::Bow:
        case gp::WeaponMode::Crossbow: return _focusRanged;
        case gp::WeaponMode::Magic:
            _focusMagicLive = _focusMagic;
            if (_simulation) _focusMagicLive.mob.priority = _simulation->hero_magic_mob_priority(_focusMagic.mob.priority);
            return _focusMagicLive;
        default: return _focusSetup;
    }
}

- (BOOL)heroDead {
    return _hero && _hero->status().state == gp::HeroState::Dead ? YES : NO;
}

- (BOOL)heroFists {
    return _hero && _hero->weapon() == gp::WeaponMode::Fist ? YES : NO;
}

- (BOOL)heroRanged {
    return _hero && (_hero->weapon() == gp::WeaponMode::Bow || _hero->weapon() == gp::WeaponMode::Crossbow) ? YES : NO;
}

- (float)targetReach {
    const gp::FocusSetup& setup = [self activeFocusSetup];
    return setup.npc.priority < 0 ? 0.0f : setup.npc.range_far;
}

- (BOOL)targetLocked {
    return _targetLocked;
}

- (void)toggleTargetLock {
    if (!_heroMode || !self.heroArmed) return;
    _targetLocked = !_targetLocked;
    if (!_targetLocked) {
        _selectedActor = UINT32_MAX;
        return;
    }
    if (_focus.kind == gp::FocusKind::Npc && [self targetAlive:_focus.index]) _selectedActor = _focus.index;
}

- (void)updateLockSwitch:(float)dt {
    if (_targetLocked && !self.heroArmed) {
        _targetLocked = NO;
        _selectedActor = UINT32_MAX;
    }
    if (!_targetLocked) return;
    const float threshold = kLockSwipe * dt * 60.0f;
    if (_lookDelta.x < -threshold) [self cycleTarget:-1];
    if (_lookDelta.x > threshold) [self cycleTarget:1];
    _lookDelta.x = 0;
}

- (void)cycleTarget:(int)step {
    if (!_heroMode || !_actors || _heroActor >= _actors->actors.size()) return;
    const gp::WeaponMode mode = _hero ? _hero->weapon() : gp::WeaponMode::None;
    const bool close = mode == gp::WeaponMode::Fist || mode == gp::WeaponMode::Melee1H || mode == gp::WeaponMode::Melee2H;
    const float reach = [self targetReach] * (_selectedActor != UINT32_MAX ? kTargetLockReach : close ? kTargetMeleeReach : 1.0f);
    if (reach <= 0) return;
    const gp::Vec3& feet = _actors->actors[_heroActor].transform.position;
    const float fx = std::sin(_yaw);
    const float fz = std::cos(_yaw);
    std::vector<std::pair<float, uint32_t>> candidates;
    for (uint32_t i = 0; i < _actors->actors.size(); ++i) {
        if (i == _heroActor || ![self targetAlive:i]) continue;
        if (_simulation && _simulation->hero_focus_hidden(i)) continue;
        const gp::Vec3& p = _actors->actors[i].transform.position;
        const float dx = p.x - feet.x;
        const float dz = p.z - feet.z;
        if (std::hypot(dx, dz) > reach) continue;
        const float side = std::atan2(dx * fz - dz * fx, dx * fx + dz * fz);
        if (std::fabs(side) > float(M_PI) * 0.5f) continue;
        if (_heroWorld) {
            const gp::Vec3 eye{feet.x, feet.y + kFocusEye, feet.z};
            const gp::Vec3 centre{p.x, p.y + kFocusEye * _actors->actors[i].scale.y, p.z};
            if (_heroWorld->blocked(eye, centre)) continue;
        }
        candidates.push_back({side, i});
    }
    if (candidates.empty()) return;
    std::sort(candidates.begin(), candidates.end());
    const uint32_t current = _selectedActor != UINT32_MAX ? _selectedActor
                             : _focus.kind == gp::FocusKind::Npc ? _focus.index : UINT32_MAX;
    size_t pick = 0;
    bool found = false;
    for (size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].second != current) continue;
        const int next = int(i) + (step < 0 ? -1 : 1);
        if (next < 0 || next >= int(candidates.size())) return;
        pick = size_t(next);
        found = true;
        break;
    }
    if (!found) {
        float best = std::numeric_limits<float>::max();
        for (size_t i = 0; i < candidates.size(); ++i) {
            if (std::fabs(candidates[i].first) >= best) continue;
            best = std::fabs(candidates[i].first);
            pick = i;
        }
    }
    _selectedActor = candidates[pick].second;
}

- (void)updateHighlight:(float)dt {
    gp::FocusKind kind = gp::FocusKind::None;
    uint32_t vob = UINT32_MAX;
    const bool busy = _interaction && _interaction->busy();
    if (!busy && (_focus.kind == gp::FocusKind::Item || (_focus.kind == gp::FocusKind::Mob && _focusName.length > 0))) {
        kind = _focus.kind;
        vob = _focus.index;
    }
    if (kind != _highlightKind || vob != _highlightVob) {
        for (uint32_t i : _highlightList) {
            if (i < _instanceHighlight.size()) _instanceHighlight[i] = 0;
        }
        _highlightList.clear();
        _highlight = 0;
        _highlightKind = kind;
        _highlightVob = vob;
        if (kind != gp::FocusKind::None && _scene && _scene->instance_vob.size() == _scene->instances.size()) {
            if (_instanceHighlight.size() != _scene->instances.size()) _instanceHighlight.assign(_scene->instances.size(), 0);
            for (size_t i = 0; i < _scene->instance_vob.size(); ++i) {
                if (_scene->instance_vob[i] != vob) continue;
                _instanceHighlight[i] = 1;
                _highlightList.push_back(uint32_t(i));
            }
        }
    }
    if (kind != gp::FocusKind::None) _highlight = std::min(1.0f, _highlight + dt * kHighlightRate);
}

- (void)updateHeroLook {
    if (!_hero || !_heroMode || !_actors || _heroActor >= _actors->actors.size() || !_world) return;
    if (_lookKey && self.heroStanding) {
        _hero->look_toward(self.headLook.x, self.headLook.y);
        _heroLooking = YES;
        return;
    }
    gp::Vec3 point{0, 0, 0};
    bool look = false;
    if (_focus.kind == gp::FocusKind::Npc && _focus.index < _actors->actors.size() && [self targetAlive:_focus.index]) {
        const gp::Actor& actor = _actors->actors[_focus.index];
        point = actor.transform.position;
        point.y += kLookHeadHeight * actor.scale.y;
        look = true;
    } else if (_focus.kind == gp::FocusKind::Item || _focus.kind == gp::FocusKind::Mob) {
        if (_focus.index < _world->vobs.size()) {
            const gp::Vob& vob = _world->vobs[_focus.index];
            point = vob.bbox.max.y > vob.bbox.min.y
                        ? gp::Vec3{(vob.bbox.min.x + vob.bbox.max.x) * 0.5f, (vob.bbox.min.y + vob.bbox.max.y) * 0.5f,
                                   (vob.bbox.min.z + vob.bbox.max.z) * 0.5f}
                        : vob.transform.position;
            look = true;
        } else if (_interaction) {
            const std::vector<gp::DroppedItem>& dropped = _interaction->dropped();
            const size_t slot = _focus.index - _world->vobs.size();
            if (slot < dropped.size()) {
                point = dropped[slot].position;
                look = true;
            }
        }
    }
    if (look) {
        _hero->look_at(point);
    } else if (_heroLooking) {
        _hero->stop_look();
    }
    _heroLooking = look;
}

- (float)instanceHighlight:(uint32_t)instance {
    return instance < _instanceHighlight.size() && _instanceHighlight[instance] ? _highlight : 0.0f;
}

- (void)updateTargetLock {
    if (_selectedActor != UINT32_MAX) {
        bool keep = _heroMode && _actors && _heroActor < _actors->actors.size() && [self targetAlive:_selectedActor];
        if (keep) {
            const gp::Vec3& feet = _actors->actors[_heroActor].transform.position;
            const gp::Vec3& p = _actors->actors[_selectedActor].transform.position;
            const gp::WeaponMode mode = _hero ? _hero->weapon() : gp::WeaponMode::None;
            const bool far = mode == gp::WeaponMode::Bow || mode == gp::WeaponMode::Crossbow || mode == gp::WeaponMode::Magic;
            keep = std::hypot(p.x - feet.x, p.z - feet.z) <= (far ? kTargetKeepRanged : kTargetKeepMelee);
        }
        if (!keep) _selectedActor = UINT32_MAX;
    }
    if (_targetLocked && _selectedActor == UINT32_MAX) _targetLocked = NO;
    if (!(self.targetHold || _targetLocked) || !_heroMode || !_actors || _heroActor >= _actors->actors.size()) return;
    if (_focus.kind != gp::FocusKind::Npc || _focus.index >= _actors->actors.size()) return;
    const gp::Vec3& feet = _actors->actors[_heroActor].transform.position;
    const gp::Vec3& p = _actors->actors[_focus.index].transform.position;
    _lookYaw = std::atan2(p.x - feet.x, p.z - feet.z);
}

- (void)updateFocus {
    _focus = gp::FocusPick{};
    NSString* name = nil;
    NSInteger agentIndex = -1;
    if (_heroMode && _actors && _world && _heroActor < _actors->actors.size()) {
        const gp::Vec3& feet = _actors->actors[_heroActor].transform.position;
        const gp::Vec3 eye{feet.x, feet.y + kFocusEye, feet.z};
        const simd_float3 forward = [self forward];
        const gp::FocusSetup& range = [self activeFocusSetup];
        const float focusReach = std::max({range.npc_long_range, range.npc.range_far, range.item.range_far, range.mob.range_far});
        _focusNear.clear();
        for (const gp::FocusCandidate& candidate : _focusStatic) {
            const gp::Vec3& p = candidate.position;
            if (std::fabs(p.x - eye.x) > focusReach || std::fabs(p.z - eye.z) > focusReach) continue;
            if (candidate.kind == gp::FocusKind::Item && _interaction && _interaction->taken(candidate.index)) continue;
            if (_gothic1 && candidate.kind == gp::FocusKind::Mob && _interaction && _interaction->occupied(candidate.index)) continue;
            _focusNear.push_back(candidate);
        }
        _focusDowned.clear();
        const gp::WeaponMode heroMode = _hero ? _hero->weapon() : gp::WeaponMode::None;
        const bool bladeDrawn = heroMode == gp::WeaponMode::Melee1H || heroMode == gp::WeaponMode::Melee2H;
        for (uint32_t i = 0; i < _actors->actors.size(); ++i) {
            if (i == _heroActor || _actors->actors[i].hidden) continue;
            const gp::Vec3& p = _actors->actors[i].transform.position;
            if (std::fabs(p.x - eye.x) > focusReach || std::fabs(p.z - eye.z) > focusReach) continue;
            gp::FocusCandidate candidate{gp::Vec3{p.x, p.y + kFocusEye, p.z}, gp::FocusKind::Npc, i};
            const size_t agent = _simulation ? _simulation->nearest_agent(p) : size_t(-1);
            const bool known = _simulation && agent < _simulation->agent_count();
            const bool dead = known && _simulation->dead(agent);
            const bool unconscious = known && !dead && _simulation->downed(agent);
            if (_gothic1) {
                if (dead && (heroMode != gp::WeaponMode::None || _simulation->empty_body(i))) continue;
                if (dead) candidate.rule = gp::FocusKind::Mob;
            } else if (bladeDrawn) {
                if (dead) continue;
                if (unconscious) {
                    _focusDowned.push_back(candidate);
                    continue;
                }
            } else if (dead) {
                candidate.rule = gp::FocusKind::Mob;
            }
            _focusNear.push_back(candidate);
        }
        if (_interaction) {
            const std::vector<gp::DroppedItem>& dropped = _interaction->dropped();
            for (size_t i = 0; i < dropped.size(); ++i) {
                const gp::Vec3& p = dropped[i].position;
                if (std::fabs(p.x - eye.x) > focusReach || std::fabs(p.z - eye.z) > focusReach) continue;
                _focusNear.push_back(gp::FocusCandidate{p, gp::FocusKind::Item, _interaction->dropped_vob(i)});
            }
        }
        const gp::HeroWorld* sightWorld = _heroWorld.get();
        const gp::StaticLight* sightMesh = _collision.get();
        const gp::StaticCollision* sightObjects = _simulation ? _simulation->objects().get() : nullptr;
        const gp::FocusSight sight = [sightWorld, sightMesh, sightObjects](const gp::Vec3& from, const gp::Vec3& to,
                                                                          const gp::FocusCandidate& candidate) {
            if (candidate.kind == gp::FocusKind::Mob) {
                if (sightMesh && sightMesh->segment_hits(from, to)) return false;
                if (candidate.box) return !sightObjects || !sightObjects->segment_hits(from, to);
                return !sightObjects || !sightObjects->segment_hits_except(from, to, candidate.index);
            }
            return !sightWorld || !sightWorld->blocked(from, to);
        };
        gp::FocusFilter filter;
        const gp::NpcSimulation* simulation = _simulation.get();
        if (heroMode == gp::WeaponMode::Magic) {
            filter = [simulation](const gp::FocusCandidate& candidate) {
                if (!simulation) return false;
                if (candidate.kind == gp::FocusKind::Npc) {
                    return simulation->hero_spell_accepts_actor(candidate.index) && !simulation->hero_focus_hidden(candidate.index);
                }
                if (candidate.kind == gp::FocusKind::Mob) return simulation->hero_spell_accepts_mob(candidate.index);
                return candidate.kind == gp::FocusKind::Item && simulation->hero_spell_accepts_item(candidate.index);
            };
        } else if (heroMode != gp::WeaponMode::None) {
            filter = [simulation](const gp::FocusCandidate& candidate) {
                if (candidate.kind == gp::FocusKind::Npc && simulation && simulation->hero_focus_hidden(candidate.index)) return false;
                return candidate.kind != gp::FocusKind::Item;
            };
        }
        _focus = gp::pick_focus([self activeFocusSetup], eye, gp::Vec3{forward.x, forward.y, forward.z}, _focusNear, sight, filter);
        if (_focus.kind == gp::FocusKind::None && !_focusDowned.empty() && _simulation) {
            const gp::FocusRule& rule = [self activeFocusSetup].npc;
            const float range = std::max(_simulation->hero_fight_range(), 1.0f);
            const float maxAzimuth = std::max(rule.azimuth, 1.0f);
            const simd_float2 ahead = simd_normalize(simd_make_float2(forward.x, forward.z));
            float best = std::numeric_limits<float>::max();
            for (const gp::FocusCandidate& candidate : _focusDowned) {
                if (_simulation->hero_focus_hidden(candidate.index)) continue;
                const simd_float2 to = simd_make_float2(candidate.position.x - eye.x, candidate.position.z - eye.z);
                const float distance = simd_length(to);
                if (distance > rule.range_far) continue;
                const float cosine = distance > 1e-3f ? simd_dot(to / distance, ahead) : 1.0f;
                const float azimuth = std::acos(std::clamp(cosine, -1.0f, 1.0f)) / kDegrees;
                if (azimuth > maxAzimuth) continue;
                const float score = 2.0f * azimuth / maxAzimuth + 8.0f * distance / range;
                if (score >= best) continue;
                best = score;
                _focus.kind = gp::FocusKind::Npc;
                _focus.index = candidate.index;
                _focus.distance = distance;
                _focus.angle = azimuth * kDegrees;
            }
        }
        if (_selectedActor != UINT32_MAX && _selectedActor < _actors->actors.size()) {
            const gp::Vec3& p = _actors->actors[_selectedActor].transform.position;
            _focus.kind = gp::FocusKind::Npc;
            _focus.index = _selectedActor;
            _focus.distance = std::hypot(p.x - eye.x, p.z - eye.z);
            _focus.angle = 0;
        }
        if (_focus.kind == gp::FocusKind::Npc && _simulation) {
            const gp::Vec3& p = _actors->actors[_focus.index].transform.position;
            const size_t agent = _simulation->nearest_agent(p);
            const std::string text = _simulation->no_focus(agent) ? std::string() : _simulation->agent_name(agent);
            if (!text.empty()) name = @(gp::decode_text(text).c_str());
            if (agent < _simulation->agent_count() && !_simulation->dead(agent)) agentIndex = NSInteger(agent);
        } else if (_focus.kind != gp::FocusKind::None) {
            std::string text;
            if (_interaction) text = _interaction->resolve(_focus).name;
            if (!text.empty()) name = @(gp::decode_text(text).c_str());
        }
    }
    const bool changed = (name == nil) != (_focusName == nil) || (name && ![name isEqualToString:_focusName]) ||
                         agentIndex != _focusAgent || _focus.kind != _focusKindShown || _focus.index != _focusIndexShown;
    _focusName = name;
    _focusAgent = agentIndex;
    _focusKindShown = _focus.kind;
    _focusIndexShown = _focus.index;
    if (changed) [self layoutLabel:name];
    if (changed && self.focusHandler) self.focusHandler(name);
}

- (void)loadLabelFont {
    if (!_vfs || !_labelFont.empty()) return;
    gp::Font font;
    if (!gp::load_font(*_vfs, "FONT_OLD_10_WHITE", font)) return;
    const auto data = _vfs->read(gp::compiled_texture_name(font.texture));
    gp::Image image;
    if (data.empty() || !gp::decode_ztex(data, image)) return;
    _labelAtlas = make_rgba_texture(_device, image);
    if (_labelAtlas) _labelFont = font;
}

- (void)layoutLabel:(NSString*)name {
    _labelLayout = gp::TextLayout{};
    if (name.length == 0 || _labelFont.empty()) return;
    gp::TextStyle style;
    style.align = gp::TextAlign::Center;
    _labelLayout = gp::layout_text(_labelFont, gp::encode_text(name.UTF8String ?: ""), style);
}

- (void)encodeLabel:(id<MTLCommandBuffer>)commands target:(id<MTLTexture>)target {
    _labelCount = 0;
    if (!_labelVisible || !_labelPipeline || !_labelAtlas || !target || _labelLayout.glyphs.empty()) return;
    const float width = float(target.width);
    const float height = float(target.height);
    const float scale = std::max(1.0f, height * kFocusLabelShare / float(_labelFont.height));
    const float text = _labelLayout.width * scale;
    const float lines = _labelLayout.height * scale;
    float left = (_labelAnchor.x * 0.5f + 0.5f) * width - text * 0.5f;
    float top = (0.5f - _labelAnchor.y * 0.5f) * height - lines;
    left = std::clamp(left, 4.0f, std::max(4.0f, width - text - 4.0f));
    const float line = float(_labelFont.height) * scale;
    top = std::clamp(top, line, std::max(line, height - line - lines));
    struct LabelVertex {
        simd_float2 position;
        simd_float2 uv;
    };
    LabelVertex* out = static_cast<LabelVertex*>(_labelQuads[_frameIndex].contents);
    auto place = [&](float x, float y) { return simd_make_float2(x / width * 2.0f - 1.0f, 1.0f - y / height * 2.0f); };
    for (const gp::TextGlyph& glyph : _labelLayout.glyphs) {
        if (_labelCount + 6 > kLabelGlyphs * 6) break;
        const float x0 = left + glyph.x * scale;
        const float y0 = top + glyph.y * scale;
        const float x1 = x0 + glyph.width * scale;
        const float y1 = y0 + glyph.height * scale;
        const LabelVertex a{place(x0, y0), simd_make_float2(glyph.u0, glyph.v0)};
        const LabelVertex b{place(x1, y0), simd_make_float2(glyph.u1, glyph.v0)};
        const LabelVertex c{place(x0, y1), simd_make_float2(glyph.u0, glyph.v1)};
        const LabelVertex d{place(x1, y1), simd_make_float2(glyph.u1, glyph.v1)};
        out[_labelCount++] = a;
        out[_labelCount++] = b;
        out[_labelCount++] = c;
        out[_labelCount++] = b;
        out[_labelCount++] = d;
        out[_labelCount++] = c;
    }
    if (_labelCount == 0) return;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:"label"];
    const simd_float4 tint = simd_make_float4(1.0f, 1.0f, 1.0f, 1.0f);
    [encoder setRenderPipelineState:_labelPipeline];
    [encoder setVertexBuffer:_labelQuads[_frameIndex] offset:0 atIndex:0];
    [encoder setFragmentTexture:_labelAtlas atIndex:0];
    [encoder setFragmentBytes:&tint length:sizeof(tint) atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_labelCount];
    [encoder endEncoding];
}

- (void)updateFocusAnchor {
    NSString* name = _focusName;
    simd_float2 ndc = simd_make_float2(0, 0);
    bool visible = false;
    if (name && _focus.kind != gp::FocusKind::None) {
        gp::Vec3 anchor{0, 0, 0};
        if (_focus.kind == gp::FocusKind::Npc && _actors && _focus.index < _actors->actors.size()) {
            const gp::Actor& actor = _actors->actors[_focus.index];
            anchor = actor.transform.position;
            anchor.y += kFocusLabelLift * actor.scale.y;
        } else if (_world && _focus.index < _world->vobs.size()) {
            const gp::Vob& vob = _world->vobs[_focus.index];
            anchor = vob.transform.position;
            const std::string visual = gp::to_upper_ascii(vob.visual);
            if (vob.bbox.max.y <= vob.bbox.min.y) {
                anchor.y += kFocusLabelGap;
            } else if (visual.ends_with(".ASC") || visual.ends_with(".MDS")) {
                anchor.y = std::min(anchor.y + (vob.bbox.max.y - anchor.y) * kFocusLabelModel, vob.bbox.max.y + kFocusLabelCap);
            } else {
                anchor.x = (vob.bbox.min.x + vob.bbox.max.x) * 0.5f;
                anchor.z = (vob.bbox.min.z + vob.bbox.max.z) * 0.5f;
                anchor.y = (vob.bbox.min.y + vob.bbox.max.y) * 0.5f + (vob.bbox.max.y - vob.bbox.min.y) * kFocusLabelBox;
            }
        } else if (_interaction && _world) {
            const std::vector<gp::DroppedItem>& dropped = _interaction->dropped();
            const size_t slot = _focus.index - _world->vobs.size();
            if (slot < dropped.size()) {
                anchor = dropped[slot].position;
                anchor.y += kFocusLabelGap;
            }
        }
        const simd_float4 clip = simd_mul(_viewProjection, simd_make_float4(anchor.x, anchor.y, anchor.z, 1.0f));
        if (clip.w > 0.001f) {
            ndc = simd_make_float2(clip.x / clip.w, clip.y / clip.w);
            visible = true;
        }
    }
    _labelAnchor = ndc;
    _labelVisible = visible;
}

- (void)setSkySettings:(const gp::SkySettings&)settings {
    _sky = settings;
}

- (uint32_t)skySlot:(gp::SkyTexture)texture frame:(int)frame {
    const int index = static_cast<int>(texture);
    if (index < 0 || index > 3) return UINT32_MAX;
    const int count = _skyFrameCounts[static_cast<size_t>(index)];
    return _skyFrameSlots[index][std::clamp(frame, 0, count - 1)];
}

- (void)drawSky:(const gp::SkyState&)state
           fog:(const gp::FogState&)fog
         frame:(const FrameUniforms&)frame
       encoder:(id<MTLRenderCommandEncoder>)encoder {
    SkyUniforms sky{};
    sky.inverse_view_projection = simd_inverse(frame.view_projection);
    sky.camera = frame.camera_position;
    const bool tonedSky = [self tonedSky];
    sky.camera.w = _domeReady && !tonedSky ? 1.0f : 0.0f;
    sky.horizon = simd_make_float4(to_simd(fog.color), 1);
    sky.sun = simd_make_float4(to_simd(state.sun_direction), 0);
    sky.moon = simd_make_float4(to_simd(state.moon_direction), _graphics.atmosphere ? kMoonHaloKeep : 1.0f);
    sky.planets = simd_make_float4(state.sun_alpha * state.sun_material, state.moon_alpha * state.moon_material,
                                   _sky.sun_size * 0.0005f, _sky.moon_size * 0.0005f);
    sky.sun_color = simd_make_float4(to_simd(state.sun_color), 1);
    sky.moon_color = simd_make_float4(to_simd(state.moon_color), 1);
    sky.plane = simd_make_float4(_planeFrame.fog_start, _planeFrame.fog_end, gp::kSkyPlaneHeight, gp::kSkyPlaneExtent);
    sky.glow_sun = frame.sun_glow;
    sky.glow_moon = simd_make_float4(to_simd(_glow.moon), frame.enhanced.z);
    sky.extra = simd_make_float4([self skyOn] ? 1.0f : 0.0f, kSunDisc, 0, 0);
    const size_t boltCount = std::min<size_t>(_bolt.size(), 12);
    for (size_t i = 0; i < boltCount; ++i) sky.bolt[i] = _bolt[i];
    sky.bolt_info = simd_make_float4(float(boltCount), _flash > 0.02f && boltCount > 1 ? _flash : 0.0f, kBoltWidth, 0);
    const gp::SkyPlaneLayer* layers[3] = {&_planeFrame.layers[0], &_planeFrame.layers[1], &_planeFrame.rain};
    id<MTLTexture> textures[3] = {nil, nil, nil};
    for (int i = 0; i < 3; ++i) {
        const gp::SkyPlaneLayer& layer = *layers[i];
        const uint32_t slot = i == 2 ? _rainSlots[2] : [self skySlot:layer.texture frame:layer.frame];
        textures[i] = slot < _textures.size() ? _textures[slot] : nil;
        const bool visible = (!_domeReady || tonedSky) && layer.visible && textures[i] != nil;
        sky.layer[i] = simd_make_float4(layer.offset.x, layer.offset.y, layer.tiling, visible ? layer.alpha : 0.0f);
        sky.layer_color[i] = simd_make_float4(to_simd(layer.color), layer.opaque ? 1.0f : 0.0f);
    }
    [encoder setRenderPipelineState:_skyPipeline];
    [encoder setDepthStencilState:_depthSky];
    [encoder setFragmentBytes:&sky length:sizeof(sky) atIndex:0];
    simd_float4 toned[21];
    for (int i = 0; i < 3; ++i) {
        const gp::TonedSkySlot& slot = _tonedSkyFrame.slots[i];
        toned[i * 7] = simd_make_float4(to_simd(slot.sky0), 0);
        toned[i * 7 + 1] = simd_make_float4(to_simd(slot.sky1), 0);
        toned[i * 7 + 2] = simd_make_float4(to_simd(slot.light0), 0);
        toned[i * 7 + 3] = simd_make_float4(to_simd(slot.light1), 0);
        toned[i * 7 + 4] = simd_make_float4(slot.gradient[0], slot.gradient[1], slot.gradient[2], slot.gradient[3]);
        toned[i * 7 + 5] = simd_make_float4(slot.color[0], slot.color[1], slot.color[2], slot.color[3]);
        toned[i * 7 + 6] = simd_make_float4(slot.horizon, 0, 0, 0);
    }
    [encoder setFragmentBytes:toned length:sizeof(toned) atIndex:2];
    for (int i = 0; i < 3; ++i) [encoder setFragmentTexture:textures[i] ?: _black atIndex:i];
    for (int i = 4; i < 6; ++i) {
        const uint32_t slot = _skySlots[i];
        id<MTLTexture> texture = slot < _textures.size() ? _textures[slot] : nil;
        [encoder setFragmentTexture:texture ?: _black atIndex:i];
    }
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    if (_domeReady && !tonedSky) {
        if (!_underwater) [self drawDomes:fog encoder:encoder];
        [encoder setRenderPipelineState:_planetPipeline];
        [encoder setVertexBytes:&sky length:sizeof(sky) atIndex:0];
        [encoder setFragmentBytes:&sky length:sizeof(sky) atIndex:0];
        for (int i = 4; i < 6; ++i) {
            const uint32_t slot = _skySlots[i];
            id<MTLTexture> texture = slot < _textures.size() ? _textures[slot] : nil;
            [encoder setFragmentTexture:texture ?: _black atIndex:i];
        }
        [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        ++_drawCalls;
        [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
        [encoder setFragmentBytes:&frame length:sizeof(frame) atIndex:1];
    }
    const double width = frame.viewport.x > 0 ? 1.0 / frame.viewport.x : 0.0;
    const double height = frame.viewport.y > 0 ? 1.0 / frame.viewport.y : 0.0;
    if (width > 0 && height > 0) [encoder setViewport:MTLViewport{0, 0, width, height, 0, 0}];
    [self drawShootingStar:frame encoder:encoder];
    [self drawBarrier:frame fog:fog encoder:encoder];
    if (width > 0 && height > 0) [encoder setViewport:MTLViewport{0, 0, width, height, 0, 1}];
    [encoder setFragmentTexture:_lightmaps atIndex:1];
    id<MTLTexture> environment = _environmentSlot < _textures.size() ? _textures[_environmentSlot] : nil;
    [encoder setFragmentTexture:environment ?: _black atIndex:2];
    id<MTLTexture> waterEnvironment = _waterEnvironmentSlot < _textures.size() ? _textures[_waterEnvironmentSlot] : nil;
    [encoder setFragmentTexture:waterEnvironment ?: _black atIndex:3];
    ++_drawCalls;
}

- (void)buildBolts {
    auto* out = static_cast<gp::BarrierVertex*>(_boltBuffers[_frameIndex].contents);
    const NSUInteger capacity = _boltBuffers[_frameIndex].length / sizeof(gp::BarrierVertex);
    NSUInteger count = 0;
    auto emit = [&](const simd_float3& p, float u, float v, float alpha) {
        if (count >= capacity) return;
        out[count++] = gp::BarrierVertex{gp::Vec3{p.x, p.y, p.z}, gp::Vec2{u, v}, alpha};
    };
    auto quad = [&](const simd_float3 corners[4], const float alphas[4], float v0, float v1) {
        emit(corners[0], 0, v0, alphas[0]);
        emit(corners[1], 1, v0, alphas[1]);
        emit(corners[2], 0, v1, alphas[2]);
        emit(corners[2], 0, v1, alphas[2]);
        emit(corners[1], 1, v0, alphas[1]);
        emit(corners[3], 1, v1, alphas[3]);
    };
    for (const gp::BarrierBolt& bolt : _barrierThunder.bolts()) {
        if (!bolt.active || !bolt.drawn) continue;
        for (int i = bolt.first; i < bolt.last; ++i) {
            simd_float3 a = to_simd(bolt.points[size_t(i)]);
            simd_float3 b = to_simd(bolt.points[size_t(i + 1)]);
            if (i + 1 == bolt.last) b = a + (b - a) * (1.0f - bolt.tail_cut);
            const simd_float3 dir = b - a;
            simd_float3 side = simd_cross(dir, _position - a);
            if (simd_length(side) < 1e-3f) continue;
            side = simd_normalize(side) * gp::kBarrierBoltWidth;
            const simd_float3 corners[4] = {a - side, a + side, b - side, b + side};
            const float ta = std::clamp(bolt.alphas[size_t(i)], 0.0f, 255.0f) / 255.0f;
            const float tb = std::clamp(bolt.alphas[size_t(i + 1)], 0.0f, 255.0f) / 255.0f;
            const float alphas[4] = {ta, ta, tb, tb};
            quad(corners, alphas, 0, 1);
        }
    }
    _boltVertexCount = count;
    const simd_float3 forward = simd_normalize([self forward]);
    const simd_float3 right = simd_normalize(simd_cross(simd_make_float3(0, 1, 0), forward));
    const simd_float3 up = simd_cross(forward, right);
    for (const gp::BarrierBolt& bolt : _barrierThunder.bolts()) {
        if (!bolt.active || bolt.parent >= 0) continue;
        const simd_float3 c = to_simd(bolt.origin);
        const simd_float3 x = right * gp::kBarrierGlowSize;
        const simd_float3 y = up * gp::kBarrierGlowSize;
        const simd_float3 corners[4] = {c - x + y, c + x + y, c - x - y, c + x - y};
        const float alphas[4] = {1, 1, 1, 1};
        quad(corners, alphas, 0, 1);
    }
    _glowVertexCount = count - _boltVertexCount;
}

- (void)drawBarrier:(const FrameUniforms&)frame
               fog:(const gp::FogState&)fog
           encoder:(id<MTLRenderCommandEncoder>)encoder {
    if (!_barrierVisible || _barrierSlot >= _textures.size() || _barrierMesh.positions.empty()) return;
    BarrierUniforms uniforms{};
    uniforms.view_projection = frame.view_projection;
    uniforms.camera = frame.camera_position;
    uniforms.fog_color = simd_make_float4(to_simd(fog.color), 1);
    uniforms.fog_range = simd_make_float4(fog.start, fog.end, 0, 0);
    uniforms.params = simd_make_float4(float(_barrierCycle.alpha()) / 255.0f, 0, 0, 0);
    const NSUInteger count = _barrierMesh.positions.size();
    [encoder setRenderPipelineState:_barrierPipeline];
    [encoder setDepthStencilState:_depthSky];
    [encoder setVertexBuffer:_barrierBuffers[_frameIndex] offset:0 atIndex:0];
    [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    [encoder setFragmentTexture:_textures[_barrierSlot] atIndex:0];
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    for (NSUInteger layer = 0; layer < 2; ++layer) {
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:layer * count vertexCount:count];
        ++_drawCalls;
    }
    uniforms.params = simd_make_float4(1, 0, 0, 0);
    [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    [encoder setVertexBuffer:_boltBuffers[_frameIndex] offset:0 atIndex:0];
    if (_boltVertexCount > 0 && _boltSlot < _textures.size()) {
        [encoder setFragmentTexture:_textures[_boltSlot] atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_boltVertexCount];
        ++_drawCalls;
    }
    if (_glowVertexCount > 0 && _glowSlot < _textures.size()) {
        [encoder setFragmentTexture:_textures[_glowSlot] atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:_boltVertexCount vertexCount:_glowVertexCount];
        ++_drawCalls;
    }
    [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
    [encoder setFragmentBytes:&frame length:sizeof(frame) atIndex:1];
}

- (void)drawShootingStar:(const FrameUniforms&)frame encoder:(id<MTLRenderCommandEncoder>)encoder {
    if (!_shootingStarVisible || !_shootingStars || !_effects || _effects->sky_pfx < 0) return;
    const gp::ParticleDef& def = _effects->definitions[static_cast<size_t>(_effects->sky_pfx)];
    const gp::ShootingStar& star = _shootingStars->star();
    const simd_float3 offset = to_simd(star.position);
    const simd_float3 cam_right = frame.camera_right.xyz;
    const simd_float3 cam_up = frame.camera_up.xyz;
    const simd_float3 velocity = to_simd(star.velocity);
    simd_float3 local = simd_make_float3(simd_dot(velocity, cam_right), simd_dot(velocity, cam_up),
                                         simd_dot(velocity, frame.camera_forward.xyz));
    if (simd_length(local) < 1e-4f) local = simd_make_float3(0, 1, 0);
    local = simd_normalize(local);
    const float t = star.life > 0 ? std::clamp(star.age / star.life, 0.0f, 1.0f) : 1.0f;
    const float scale = 1.0f + (def.size_end_scale - 1.0f) * t;
    const simd_float3 axis_x = (cam_up * local.x - cam_right * local.y) * (def.size_start.x * scale);
    const simd_float3 axis_y = (cam_right * local.x + cam_up * local.y) * (def.size_start.y * scale);
    const simd_float3 center = frame.camera_position.xyz + offset;
    const float alpha = def.alpha_start + (def.alpha_end - def.alpha_start) * t;
    const gp::Vec3 color{def.color_start.x + (def.color_end.x - def.color_start.x) * t,
                         def.color_start.y + (def.color_end.y - def.color_start.y) * t,
                         def.color_start.z + (def.color_end.z - def.color_start.z) * t};
    const uint32_t packed = pack_rgba(color.x, color.y, color.z, alpha);
    const simd_float3 corners[4] = {center - axis_x + axis_y, center + axis_x + axis_y, center - axis_x - axis_y,
                                    center + axis_x - axis_y};
    static const float uvs[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    SpriteVertex vertices[4];
    for (int i = 0; i < 4; ++i) {
        vertices[i].position[0] = corners[i].x;
        vertices[i].position[1] = corners[i].y;
        vertices[i].position[2] = corners[i].z;
        vertices[i].uv[0] = uvs[i][0];
        vertices[i].uv[1] = uvs[i][1];
        vertices[i].color = packed;
    }
    [encoder setRenderPipelineState:_spritePipelines[static_cast<uint8_t>(def.blend)]];
    [encoder setDepthStencilState:_depthSky];
    const float trail = _graphics.shooting_star_trails ? gp::shooting_star_trail_length(star) : 0.0f;
    if (trail > 1.0f) {
        const simd_float3 direction = simd_normalize(velocity);
        simd_float3 side = simd_cross(direction, simd_normalize(offset));
        if (simd_length(side) > 1e-4f) {
            side = simd_normalize(side);
            const gp::Vec2 at = _effects->sky_pfx_head;
            const simd_float3 head = center + axis_x * (2.0f * at.x - 1.0f) + axis_y * (1.0f - 2.0f * at.y);
            const simd_float3 tail = head - direction * trail;
            const simd_float3 trailCorners[4] = {head - side * gp::kShootingStarTrailHeadWidth,
                                                 head + side * gp::kShootingStarTrailHeadWidth,
                                                 tail - side * gp::kShootingStarTrailTailWidth,
                                                 tail + side * gp::kShootingStarTrailTailWidth};
            SpriteVertex trailVertices[4];
            const uint32_t trailColor = pack_rgba(color.x, color.y * 0.96f, color.z * 0.88f, alpha);
            for (int i = 0; i < 4; ++i) {
                trailVertices[i].position[0] = trailCorners[i].x;
                trailVertices[i].position[1] = trailCorners[i].y;
                trailVertices[i].position[2] = trailCorners[i].z;
                trailVertices[i].uv[0] = uvs[i][0];
                trailVertices[i].uv[1] = uvs[i][1];
                trailVertices[i].color = trailColor;
            }
            const uint32_t trailSlot = [self spriteSlot:_effects->sky_pfx_trail time:0 fps:0 looping:false];
            id<MTLTexture> trailTexture = trailSlot < _textures.size() ? _textures[trailSlot] : nil;
            if (trailTexture) {
                [encoder setVertexBytes:trailVertices length:sizeof(trailVertices) atIndex:0];
                [encoder setFragmentTexture:trailTexture atIndex:0];
                [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                    indexCount:6
                                     indexType:MTLIndexTypeUInt32
                                   indexBuffer:_spriteIndices
                             indexBufferOffset:0];
                ++_drawCalls;
            }
        }
    }
    const uint32_t slot = [self spriteSlot:def.texture time:_time fps:def.texture_fps looping:def.texture_looping];
    id<MTLTexture> texture = slot < _textures.size() ? _textures[slot] : nil;
    [encoder setVertexBytes:vertices length:sizeof(vertices) atIndex:0];
    [encoder setFragmentTexture:texture ?: _white atIndex:0];
    [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:6
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:_spriteIndices
                 indexBufferOffset:0];
    ++_drawCalls;
}

- (void)drawDomes:(const gp::FogState&)fog encoder:(id<MTLRenderCommandEncoder>)encoder {
    const simd_float3 forward = simd_normalize([self forward]);
    DomeUniforms dome{};
    dome.rotation_projection =
        simd_mul(perspective_reverse_z(_fovY, _viewAspect, kNear, std::max(_farClip, kNear * 2)),
                 look_to_lh(simd_make_float3(0, 0, 0), forward, simd_make_float3(0, 1, 0)));
    dome.horizon = simd_make_float4(to_simd(_domeFrame.horizon), 1);
    dome.zenith = simd_make_float4(to_simd(_domeFrame.zenith), 1);
    dome.zenith.w = _flash;
    const float skyScale = _zoneState.sky_scale;
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    auto draw = [&](int mesh, id<MTLTexture> texture, bool additive) {
        [encoder setRenderPipelineState:_domePipelines[additive ? 1 : 0]];
        [encoder setVertexBuffer:_domeVertices[mesh] offset:0 atIndex:0];
        [encoder setVertexBytes:&dome length:sizeof(dome) atIndex:1];
        [encoder setFragmentBytes:&dome length:sizeof(dome) atIndex:1];
        [encoder setFragmentTexture:texture ?: _black atIndex:0];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:_domeIndexCount[mesh]
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:_domeIndices[mesh]
                     indexBufferOffset:0];
        ++_drawCalls;
    };
    if (skyScale <= 0) return;
    const bool enhanced = [self skyOn];
    const simd_float3 sun = simd_normalize(to_simd(_skyFrame.sun_direction));
    const simd_float3 moon = simd_normalize(to_simd(_skyFrame.moon_direction));
    const bool byMoon = sun.y < -0.05f;
    const float rainLight = 1.0f - kCloudRainLight * std::clamp(_rainWeight, 0.0f, 1.0f);
    dome.light = simd_make_float4(byMoon ? moon : sun,
                                  (byMoon ? kCloudMoonLight * std::clamp(_skyFrame.moon_alpha, 0.0f, 1.0f) : 1.0f) * rainLight);
    dome.light_color = byMoon ? simd_make_float4(0.55f, 0.65f, 0.85f, 0) : simd_make_float4(1, 1, 1, 1);
    for (int layer = 0; layer < 2; ++layer) {
        const gp::SkyLayerFrame& frame = _domeFrame.layers[layer];
        if (!frame.visible) continue;
        const uint32_t slot = [self skySlot:frame.texture frame:frame.frame];
        const bool stars = frame.texture == gp::SkyTexture::Night0;
        dome.color = simd_make_float4(to_simd(frame.color), 1);
        dome.offset = simd_make_float4(_domeOffsets[layer], 0, 0);
        dome.params = simd_make_float4(skyScale, 0, 0, 0);
        dome.uv_map = _domeUVMaps[layer];
        dome.extra = simd_make_float4(enhanced && !stars && _graphics.cloud_lighting ? 1.0f : 0.0f,
                                      enhanced && stars ? 1.0f : 0.0f, _time, enhanced ? 1.0f : 0.0f);
        draw(layer, slot < _textures.size() ? _textures[slot] : nil, false);
        if (layer == 0 && !enhanced) {
            dome.params = simd_make_float4(skyScale, 1, 0, 0);
            draw(3, nil, true);
        }
    }
    const float rain = gp::rain_cloud_alpha(_rainWeight) * skyScale;
    if (rain > 0) {
        dome.color = simd_make_float4(to_simd(_skyFrame.clouds), 1);
        dome.offset = simd_make_float4(_domeOffsets[2], 0, 0);
        dome.params = simd_make_float4(rain, 0, 1, 0);
        dome.uv_map = _domeUVMaps[2];
        dome.extra = simd_make_float4(enhanced && _graphics.cloud_lighting ? 1.0f : 0.0f, 0, _time, enhanced ? 1.0f : 0.0f);
        const uint32_t slot = _rainSlots[2];
        draw(2, slot < _textures.size() ? _textures[slot] : nil, false);
    }
}

- (bool)groupOn:(int32_t)group {
    return group < 0 || (size_t(group) < _groupStates.size() && _groupStates[group]);
}

- (void)collectRoomLights:(RoomLights&)lights frustum:(const Frustum&)frustum night:(float)night {
    _night = night;
    lights.count = simd_make_uint4(0, 0, _bakedLayers, 0);
    lights.params = simd_make_float4(1, 0, _graphics.bicubic_lightmaps ? 1.0f : 0.0f, _bakedLayers ? night * kNightInterior : 0.0f);
    if (!_graphics.interior_light) return;
    std::vector<std::pair<float, size_t>> openings;
    for (size_t i = 0; i < _spills.size(); ++i) {
        const Spill& spill = _spills[i];
        const gp::Vec3& c = spill.opening.center;
        const float d = simd_distance(simd_make_float3(c.x, c.y, c.z), _position);
        if (d - spill.range > kSpillReach) continue;
        gp::Aabb sphere;
        sphere.extend(gp::Vec3{c.x - spill.range, c.y - spill.range, c.z - spill.range});
        sphere.extend(gp::Vec3{c.x + spill.range, c.y + spill.range, c.z + spill.range});
        if (!intersects(frustum, sphere)) continue;
        openings.emplace_back(std::max(d - spill.range, 0.0f), i);
    }
    const size_t spills = std::min<size_t>(openings.size(), kMaxSpills);
    std::partial_sort(openings.begin(), openings.begin() + static_cast<long>(spills), openings.end());
    lights.count.y = static_cast<uint32_t>(spills);
    for (size_t k = 0; k < spills; ++k) {
        const Spill& spill = _spills[openings[k].second];
        const float dark = night * kNightInterior;
        gp::Vec3 sum{spill.baked.x + (spill.night.x - spill.baked.x) * dark, spill.baked.y + (spill.night.y - spill.baked.y) * dark,
                     spill.baked.z + (spill.night.z - spill.baked.z) * dark};
        for (const SpillSource& source : spill.sources) {
            if (source.group == -2 || ![self groupOn:source.group]) continue;
            const RoomLight& room = source.light;
            const gp::LightInfo& light = room.light;
            const gp::Vec3 color = animate<gp::Vec3>(light.colors, light.color_fps,
                                                     light.color_smooth || _graphics.smooth_light_animation, _time,
                                                     light.color, lerp_vec);
            const gp::Vec3 d{room.position.x - spill.opening.center.x, room.position.y - spill.opening.center.y,
                             room.position.z - spill.opening.center.z};
            const float t = std::clamp(1.0f - std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) / light.range, 0.0f, 1.0f);
            const float w = t * t * (3.0f - 2.0f * t) * 0.5f / 255.0f;
            sum = gp::Vec3{sum.x + color.x * w, sum.y + color.y * w, sum.z + color.z * w};
        }
        const gp::Opening& o = spill.opening;
        lights.spill_position_range[k] = simd_make_float4(o.rect_center.x, o.rect_center.y, o.rect_center.z, spill.range);
        lights.spill_direction[k] = simd_make_float4(o.outward.x, o.outward.y, o.outward.z,
                                                     o.rect_center.x * o.outward.x + o.rect_center.y * o.outward.y +
                                                         o.rect_center.z * o.outward.z);
        lights.spill_side[k] = simd_make_float4(o.half_side.x, o.half_side.y, o.half_side.z, 0);
        for (size_t j = 0; j < 2; ++j) {
            lights.spill_lamp[k * 2 + j] = simd_make_float4(0, 0, 0, 0);
            lights.spill_lamp_color[k * 2 + j] = simd_make_float4(0, 0, 0, 0);
            if (j >= spill.lamps.size() || (spill.lamps[j].group != -2 && ![self groupOn:spill.lamps[j].group])) continue;
            const RoomLight& lamp = spill.lamps[j].light;
            const gp::Vec3 color = animate<gp::Vec3>(lamp.light.colors, lamp.light.color_fps,
                                                     lamp.light.color_smooth || _graphics.smooth_light_animation, _time,
                                                     lamp.light.color, lerp_vec);
            const float w = kRoomDirect / 255.0f;
            lights.spill_lamp[k * 2 + j] = simd_make_float4(lamp.position.x, lamp.position.y, lamp.position.z,
                                                            lamp.light.range * kLampReach);
            lights.spill_lamp_color[k * 2 + j] = simd_make_float4(color.x * w, color.y * w, color.z * w, 0);
        }
        lights.spill_up[k] = simd_make_float4(o.half_up.x, o.half_up.y, o.half_up.z, 0);
        lights.spill_color[k] = simd_make_float4(sum.x, sum.y, sum.z, kSpillGain);
    }
}

- (void)encodeJob:(void (^)(id<MTLCommandBuffer> buffer))job {
    id<MTLCommandBuffer> buffer = [_queue commandBuffer];
    [buffer enqueue];
    dispatch_group_async(_encodeGroup, _encodeQueue, ^{
        job(buffer);
        [buffer commit];
    });
}

- (void)setUpSectors:(const gp::SceneGeometry&)scene {
    const size_t count = scene.sector_names.size();
    _sectorActive.assign(count, 0);
    _sectorBox.assign(count, simd_make_float4(0, 0, 0, 0));
    _sectorPortals.assign(count, {});
    _outdoorPortals.clear();
    _sectorLookup.clear();
    _pointSectors.clear();
    for (size_t i = 0; i < count; ++i) _sectorLookup[scene.sector_names[i]] = int32_t(i);
    _sectorBounds.assign(count, gp::Aabb{});
    for (size_t r = 0; r < scene.world_ranges.size() && r < scene.world_range_sectors.size(); ++r) {
        const int32_t sector = scene.world_range_sectors[r];
        if (sector < 0 || size_t(sector) >= count) continue;
        const gp::DrawRange& range = scene.world_ranges[r];
        for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
            const auto& v = scene.world_vertices[scene.world_indices[i]];
            _sectorBounds[size_t(sector)].extend(gp::Vec3{v.position[0], v.position[1], v.position[2]});
        }
    }
    std::vector<float> points;
    _portalFirst.clear();
    _portalCount.clear();
    for (uint32_t p = 0; p < scene.portals.size(); ++p) {
        const gp::ScenePortal& portal = scene.portals[p];
        if (portal.front >= 0) _sectorPortals[size_t(portal.front)].push_back(p);
        else if (portal.back >= 0) _outdoorPortals.push_back(p);
        _portalFirst.push_back(uint32_t(points.size() / 3));
        for (size_t i = 1; i + 1 < portal.points.size(); ++i) {
            for (size_t k : {size_t(0), i, i + 1}) {
                points.insert(points.end(), {portal.points[k].x, portal.points[k].y, portal.points[k].z});
            }
        }
        _portalCount.push_back(uint32_t(points.size() / 3) - _portalFirst.back());
    }
    _portalAlpha.assign(scene.portals.size(), 0);
    _portalOpen.assign(scene.portals.size(), 0);
    _portalVertices = points.empty() ? nil
                                     : [_device newBufferWithBytes:points.data()
                                                            length:points.size() * sizeof(float)
                                                           options:MTLResourceStorageModeShared];
}

- (bool)portalBox:(const gp::ScenePortal&)portal box:(simd_float4&)box {
    bool outside[6] = {true, true, true, true, true, true};
    bool behind = false;
    simd_float4 b = simd_make_float4(2, 2, -2, -2);
    for (const gp::Vec3& p : portal.points) {
        const simd_float4 c = simd_mul(_sectorMatrix, simd_make_float4(p.x, p.y, p.z, 1));
        outside[0] = outside[0] && c.x < -c.w;
        outside[1] = outside[1] && c.x > c.w;
        outside[2] = outside[2] && c.y < -c.w;
        outside[3] = outside[3] && c.y > c.w;
        outside[4] = outside[4] && c.z < 0;
        outside[5] = outside[5] && c.w < 1.0f;
        if (c.w < 1.0f) {
            behind = true;
            continue;
        }
        b = simd_make_float4(std::min(b.x, c.x / c.w), std::min(b.y, c.y / c.w), std::max(b.z, c.x / c.w), std::max(b.w, c.y / c.w));
    }
    for (bool o : outside) {
        if (o) return false;
    }
    if (behind) b = simd_make_float4(-1, -1, 1, 1);
    box = simd_make_float4(std::max(b.x, -1.0f), std::max(b.y, -1.0f), std::min(b.z, 1.0f), std::min(b.w, 1.0f));
    return box.x < box.z && box.y < box.w;
}

- (int)portalAlpha:(const gp::ScenePortal&)portal open:(bool&)open {
    const gp::Vec3& first = portal.points.front();
    gp::Vec3 at = first;
    float near = 1.44e6f;
    float far = 3.24e6f;
    float scale = 0.00014166666f;
    if (portal.type == 2) {
        at = gp::Vec3{0, 0, 0};
        for (const gp::Vec3& p : portal.points) at = gp::Vec3{at.x + p.x, at.y + p.y, at.z + p.z};
        const float k = 1.0f / float(portal.points.size());
        at = gp::Vec3{at.x * k, at.y * k, at.z * k};
        near = 1.6e7f;
        far = 3.025e7f;
        scale = 1.7894738e-5f;
    }
    const float d2 = simd_distance_squared(_position, simd_make_float3(at.x, at.y, at.z));
    if (portal.type != 1 && portal.type != 2) {
        open = d2 < 1.6e7f;
        return 255;
    }
    if (d2 > far) {
        open = false;
        return 255;
    }
    open = true;
    return d2 < near ? 0 : std::min(255, int(std::lround((d2 - near) * scale)));
}

- (void)activateSector:(int32_t)sector box:(simd_float4)box from:(int32_t)parent depth:(int)depth {
    if (depth > 40 || sector < 0 || size_t(sector) >= _sectorActive.size()) return;
    if (!_sectorActive[size_t(sector)]) {
        _sectorActive[size_t(sector)] = 1;
        _sectorBox[size_t(sector)] = box;
    } else {
        const simd_float4 old = _sectorBox[size_t(sector)];
        const simd_float4 grown = simd_make_float4(std::min(old.x, box.x), std::min(old.y, box.y), std::max(old.z, box.z), std::max(old.w, box.w));
        if (simd_equal(grown, old)) return;
        _sectorBox[size_t(sector)] = grown;
        box = grown;
    }
    const gp::SceneGeometry& scene = *_scene;
    for (uint32_t index : _sectorPortals[size_t(sector)]) {
        const gp::ScenePortal& portal = scene.portals[index];
        const simd_float3 n = simd_make_float3(portal.normal.x, portal.normal.y, portal.normal.z);
        if (simd_dot(n, _position) < portal.distance) continue;
        simd_float4 own;
        if (![self portalBox:portal box:own]) continue;
        bool open = false;
        const int alpha = [self portalAlpha:portal open:open];
        _portalAlpha[index] = uint8_t(std::max<int>(_portalAlpha[index], alpha));
        if (!open) continue;
        const simd_float4 clipped = simd_make_float4(std::max(own.x, box.x), std::max(own.y, box.y), std::min(own.z, box.z), std::min(own.w, box.w));
        if (clipped.x >= clipped.z || clipped.y >= clipped.w) continue;
        _portalOpen[index] = 1;
        if (portal.back >= 0 && portal.back != parent) {
            [self activateSector:portal.back box:clipped from:sector depth:depth + 1];
        }
    }
}

- (const std::vector<int32_t>&)sectorsOf:(simd_float3)point {
    static const std::vector<int32_t> none;
    if (!_collision || _sectorLookup.empty()) return none;
    const auto cell = [](float v) { return uint64_t(uint32_t(int32_t(std::floor(v / 25.0f))) & 0x1FFFFFu); };
    const uint64_t key = cell(point.x) | (cell(point.y) << 21) | (cell(point.z) << 42);
    const auto found = _pointSectors.find(key);
    if (found != _pointSectors.end()) return found->second;
    if (_pointSectors.size() > 65536) _pointSectors.clear();
    std::vector<int32_t> sectors;
    const std::string* material = _collision->ground_material(gp::Vec3{point.x, point.y + 10.0f, point.z}, 5000.0f);
    if (material && material->size() > 2 && (*material)[0] == 'S' && (*material)[1] == ':') {
        const size_t end = material->find('_', 2);
        if (end != std::string::npos) {
            const auto it = _sectorLookup.find(gp::to_upper_ascii(material->substr(2, end - 2)));
            if (it != _sectorLookup.end()) sectors.push_back(it->second);
        }
    }
    if (!sectors.empty()) {
        for (size_t i = 0; i < _sectorBounds.size(); ++i) {
            const gp::Aabb& b = _sectorBounds[i];
            if (b.empty() || int32_t(i) == sectors.front()) continue;
            if (point.x > b.min.x - kSectorSlack && point.x < b.max.x + kSectorSlack && point.y > b.min.y - kSectorSlack &&
                point.y < b.max.y + kSectorSlack && point.z > b.min.z - kSectorSlack && point.z < b.max.z + kSectorSlack) {
                sectors.push_back(int32_t(i));
            }
        }
    }
    return _pointSectors.emplace(key, std::move(sectors)).first->second;
}

- (bool)sectorHidden:(simd_float3)point {
    if (_sectorActive.empty()) return false;
    const std::vector<int32_t>& sectors = [self sectorsOf:point];
    if (sectors.empty()) return false;
    for (int32_t sector : sectors) {
        if (sector >= 0 && size_t(sector) < _sectorActive.size() && _sectorActive[size_t(sector)]) return false;
    }
    return true;
}

- (void)activateSectors:(simd_float4x4)viewProjection {
    if (!_scene || _sectorActive.empty()) return;
    std::fill(_sectorActive.begin(), _sectorActive.end(), 0);
    std::fill(_portalAlpha.begin(), _portalAlpha.end(), 0);
    std::fill(_portalOpen.begin(), _portalOpen.end(), 0);
    _sectorMatrix = viewProjection;
    const simd_float4 full = simd_make_float4(-1, -1, 1, 1);
    for (size_t i = 0; i < _sectorBounds.size(); ++i) {
        const gp::Aabb& b = _sectorBounds[i];
        if (b.empty()) continue;
        if (_position.x > b.min.x - 50.0f && _position.x < b.max.x + 50.0f && _position.y > b.min.y - 50.0f &&
            _position.y < b.max.y + 50.0f && _position.z > b.min.z - 50.0f && _position.z < b.max.z + 50.0f) {
            [self activateSector:int32_t(i) box:full from:-1 depth:0];
        }
    }
    if (_collision) {
        const std::string* material = _collision->ground_material(gp::Vec3{_position.x, _position.y + 50.0f, _position.z}, 50000.0f);
        if (material && material->size() > 2 && (*material)[0] == 'S' && (*material)[1] == ':') {
            const size_t end = material->find('_', 2);
            if (end != std::string::npos) {
                const auto it = _sectorLookup.find(gp::to_upper_ascii(material->substr(2, end - 2)));
                if (it != _sectorLookup.end()) [self activateSector:it->second box:full from:-1 depth:0];
            }
        }
    }
    const gp::SceneGeometry& scene = *_scene;
    for (uint32_t index : _outdoorPortals) {
        const gp::ScenePortal& portal = scene.portals[index];
        const simd_float3 n = simd_make_float3(portal.normal.x, portal.normal.y, portal.normal.z);
        if (simd_dot(n, _position) < portal.distance) continue;
        simd_float4 box;
        if (![self portalBox:portal box:box]) continue;
        bool open = false;
        const int alpha = [self portalAlpha:portal open:open];
        _portalAlpha[index] = uint8_t(std::max<int>(_portalAlpha[index], alpha));
        if (!open) continue;
        _portalOpen[index] = 1;
        [self activateSector:portal.back box:box from:-1 depth:0];
    }
}

- (void)drawPortals:(id<MTLRenderCommandEncoder>)encoder {
    if (!_portalPipeline || !_portalVertices || !_scene) return;
    bool bound = false;
    for (size_t i = 0; i < _portalAlpha.size(); ++i) {
        if (_portalAlpha[i] < 2 || _portalCount[i] == 0) continue;
        if (!bound) {
            [encoder setRenderPipelineState:_portalPipeline];
            [encoder setDepthStencilState:_depthRead];
            [encoder setCullMode:MTLCullModeNone];
            [encoder setVertexBuffer:_portalVertices offset:0 atIndex:0];
            bound = true;
        }
        const gp::Vec3& c = _scene->portals[i].color;
        const simd_float4 color = simd_make_float4(c.x, c.y, c.z, float(_portalAlpha[i]) / 255.0f);
        [encoder setFragmentBytes:&color length:sizeof(color) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:_portalFirst[i] vertexCount:_portalCount[i]];
    }
}

- (void)spawnLandingDust {
    const gp::HeroStatus& status = _hero->status();
    const bool landed = status.dust > _heroDust;
    _heroDust = status.dust;
    if (!landed || !_effects || !_simulator || _heroActor >= _actors->actors.size()) return;
    const auto found = _effects->definition_names.find("PFX_DUST");
    if (found == _effects->definition_names.end() || found->second >= _effects->definitions.size()) return;
    const gp::Actor& actor = _actors->actors[_heroActor];
    if (actor.asset >= _actors->assets.size()) return;
    const gp::Aabb& box = _actors->assets[actor.asset].hierarchy.bbox;
    if (box.max.x < box.min.x) return;
    const float c = std::fabs(std::cos(_hero->yaw()));
    const float s = std::fabs(std::sin(_hero->yaw()));
    const float width = box.max.x - box.min.x;
    const float depth = box.max.z - box.min.z;
    gp::ParticleDef def = _effects->definitions[found->second];
    def.shape_dim.x = (c * width + s * depth) * kLandDustShape;
    def.shape_dim.z = (s * width + c * depth) * kLandDustShape;
    def.pps = std::clamp(def.shape_dim.x * def.shape_dim.z * kLandDustDensity, kLandDustMin, kLandDustMax);
    gp::Transform at;
    at.position = status.dust_at;
    _simulator->release_when_dead(_simulator->spawn(def, at));
}

- (void)updateWaterRings:(float)dt {
    for (size_t i = 0; i < _waterRings.size();) {
        WaterRing& ring = _waterRings[i];
        ring.age += dt * 1000.0f;
        if (ring.age >= ring.life) {
            ring = _waterRings.back();
            _waterRings.pop_back();
            continue;
        }
        ++i;
    }
    if (!_actors || !_surfaceWorld || !_hero || _ringSlot == UINT32_MAX || dt <= 0) return;
    if (_ringStates.size() != _actors->actors.size()) _ringStates.assign(_actors->actors.size(), RingState{});
    const gp::GuildMovement& heroMovement = _hero->movement();
    _waveSources.clear();
    uint32_t splashDef = UINT32_MAX;
    if (_effects && _simulator) {
        const auto found = _effects->definition_names.find("PFX_WATERSPLASH");
        if (found != _effects->definition_names.end()) splashDef = found->second;
    }
    for (size_t a = 0; a < _actors->actors.size(); ++a) {
        const gp::Actor& actor = _actors->actors[a];
        RingState& state = _ringStates[a];
        const gp::Vec3& q = actor.transform.position;
        const simd_float3 p = simd_make_float3(q.x, q.y, q.z);
        const simd_float3 velocity = state.valid ? (p - state.last) / dt : simd_make_float3(0, 0, 0);
        state.last = p;
        state.valid = true;
        state.velocity[state.next] = velocity;
        state.next = (state.next + 1) % uint32_t(state.velocity.size());
        if (actor.hidden || simd_distance_squared(p, _position) > kRingReach * kRingReach) continue;
        float surface = 0;
        if (!_surfaceWorld->water(q, surface)) continue;
        float floor = q.y;
        gp::Vec3 normal{0, 1, 0};
        float ground = 0;
        if (_surfaceWorld->ground(gp::Vec3{q.x, q.y + 50.0f, q.z}, 10000.0f, ground, normal)) floor = std::min(floor, ground);
        const float depth = surface - floor;
        gp::GuildMovement own = a == _heroActor || !_simulation ? heroMovement : _simulation->movement_of_actor(uint32_t(a));
        if (own.water_knee <= 0 && own.water_chest <= 0) own = heroMovement;
        const int level = depth < own.water_knee ? 0 : (depth < own.water_chest ? 1 : 2);
        bool airborne = false;
        bool diving = false;
        if (a == _heroActor) {
            const gp::HeroState hs = _hero->status().state;
            airborne = hs == gp::HeroState::Jump || hs == gp::HeroState::Fall;
            diving = hs == gp::HeroState::Dive;
        }
        bool splashed = false;
        if (airborne && level > 0 && splashDef != UINT32_MAX) {
            float feet = q.y;
            float head = q.y + 180.0f;
            if (actor.asset < _actors->assets.size()) {
                const gp::Aabb& box = _actors->assets[actor.asset].hierarchy.bbox;
                if (box.max.y >= box.min.y) head = q.y + (box.max.y - box.min.y);
            }
            if (feet < surface && surface < head) {
                gp::Transform at;
                at.position = gp::Vec3{q.x, surface, q.z};
                const uint32_t emitter = _simulator->spawn(_effects->definitions[splashDef], at);
                _simulator->release_when_dead(emitter);
                splashed = true;
            }
        }
        if (!splashed && (level == 0 || diving || airborne || q.y > surface)) continue;
        simd_float3 average = simd_make_float3(0, 0, 0);
        for (const simd_float3& v : state.velocity) average += v;
        average /= float(state.velocity.size());
        if (simd_distance_squared(p, _position) < kWaveReach * kWaveReach) {
            const float speed = simd_length(simd_make_float2(average.x, average.z));
            const float strength = splashed ? kWaveImpulse * kWaveSplash
                                            : kWaveImpulse * std::clamp(speed / kWaveSpeedRef, kWaveIdle, 1.5f);
            _waveSources.push_back(simd_make_float4(q.x, q.z, kWaveRadius, strength));
        }
        float s = 1.0f;
        if (actor.asset < _actors->assets.size()) {
            const gp::Aabb& box = _actors->assets[actor.asset].hierarchy.bbox;
            if (box.max.x >= box.min.x) s = ((box.max.x - box.min.x) + (box.max.z - box.min.z)) * 0.5f * kRingScale;
        }
        float c[3] = {std::fabs(average.x), std::fabs(average.y), std::fabs(average.z)};
        std::sort(c, c + 3);
        const float length = 15.0f / 16.0f * c[2] + 3.0f / 8.0f * (c[0] + c[1]);
        if (state.timer <= 0 || simd_length_squared(average) > 900.0f * s) {
            const float k = 1.0f + 0.08f * length;
            const float end = std::max(std::min(2.0f * k + 50.0f, 100.0f), k);
            _ringRandom = _ringRandom * 1664525u + 1013904223u;
            const float u = float(_ringRandom >> 8) / float(1u << 24) * 2.0f - 1.0f;
            _waterRings.push_back(WaterRing{simd_make_float3(q.x, surface + 1.0f, q.z), k * s, end * s, 2500.0f + 500.0f * u, 0});
            state.timer = 500.0f - 0.1f * length * s;
        }
        state.timer -= dt * 1000.0f;
    }
}

- (void)collectLightVolumes:(const Frustum&)frustum {
    _lightVolumes.clear();
    _lightVolumeStatic.clear();
    std::vector<std::pair<float, size_t>> order;
    auto add = [&](const gp::LightInfo& light, const gp::Vec3& p, int32_t staticIndex, bool castsStatic) {
        const simd_float3 at = simd_make_float3(p.x, p.y, p.z);
        const float near = simd_distance_squared(at, _position);
        const float reach = kLightVolumeReach * kLightVolumeReach;
        if (near > reach) return;
        const bool smooth = _graphics.smooth_light_animation;
        const float range = light.range *
            animate<float>(light.range_scale, light.range_fps, light.range_smooth || smooth, _time, 1.0f, lerp_float);
        if (range <= 0) return;
        gp::Aabb sphere;
        sphere.extend(gp::Vec3{p.x - range, p.y - range, p.z - range});
        sphere.extend(gp::Vec3{p.x + range, p.y + range, p.z + range});
        if (!intersects(frustum, sphere)) return;
        const gp::Vec3 color =
            animate<gp::Vec3>(light.colors, light.color_fps, light.color_smooth || smooth, _time, light.color, lerp_vec);
        const float fade = std::clamp(reach - near, 0.0f, 0.2f * reach) / (0.2f * reach);
        const float scale = 1.2f * fade / 255.0f;
        const bool inside = range * range * 1.1f > near;
        order.emplace_back(near, _lightVolumes.size());
        _lightVolumes.push_back(LightVolume{simd_make_float4(at, range),
                                            simd_make_float4(color.x * scale, color.y * scale, color.z * scale, range),
                                            simd_make_int4(inside ? 1 : 2, -1, 0, castsStatic ? 1 : 0)});
        _lightVolumeStatic.push_back(staticIndex);
    };
    const size_t count = std::min(_lightInfos.size(), _lightPositions.size());
    for (size_t i = 0; i < count; ++i) {
        if (i < _lightGroups.size() && ![self groupOn:_lightGroups[i]]) continue;
        if (i < _lightOff.size() && _lightOff[i]) continue;
        add(_lightInfos[i], _lightPositions[i], -1, i < _lightCastsStatic.size() && _lightCastsStatic[i] != 0);
    }
    for (size_t i = 0; i < _staticPointLights.size(); ++i) {
        const StaticPointLight& light = _staticPointLights[i];
        add(light.info, gp::Vec3{light.position.x, light.position.y, light.position.z}, int32_t(i), false);
    }
    std::sort(order.begin(), order.end());
    std::vector<LightVolume> volumes;
    std::vector<int32_t> statics;
    volumes.reserve(order.size());
    statics.reserve(order.size());
    for (const auto& [d, k] : order) {
        volumes.push_back(_lightVolumes[k]);
        statics.push_back(_lightVolumeStatic[k]);
    }
    _lightVolumes = std::move(volumes);
    _lightVolumeStatic = std::move(statics);
}

- (Frustum)sphereFrustum:(simd_float3)center radius:(float)radius {
    const float r = std::max(radius, 1.0f);
    const simd_float4x4 box = simd_matrix(simd_make_float4(1.0f / r, 0, 0, 0), simd_make_float4(0, 1.0f / r, 0, 0),
                                          simd_make_float4(0, 0, 0.5f / r, 0),
                                          simd_make_float4(-center.x / r, -center.y / r, 0.5f - 0.5f * center.z / r, 1));
    return make_frustum(box);
}

- (void)prepareLightCubes:(id<MTLCommandBuffer>)commands frame:(const FrameUniforms&)frame now:(float)time {
    if (!_cubeSlots || !_cubePool || !_cubeSkinnedPipeline) return;
    ++_cubeFrame;
    id<MTLBlitCommandEncoder> blit = nil;
    auto blitter = [&]() {
        if (!blit) blit = [commands blitCommandEncoder];
        return blit;
    };
    id<MTLBuffer> staging = _cubeStaging[_frameIndex];
    int uploads = 0;
    for (size_t k = 0; k < _lightVolumes.size(); ++k) {
        const int32_t index = _lightVolumeStatic[k];
        if (index < 0) continue;
        StaticPointLight& light = _staticPointLights[size_t(index)];
        if (light.baked < 0) continue;
        if (light.pool >= 0 && _poolOwner[size_t(light.pool)] == index) {
            _poolStamp[size_t(light.pool)] = _cubeFrame;
            _lightVolumes[k].params.y = light.pool * 6;
            _lightVolumes[k].params.z = 1;
            continue;
        }
        if (uploads >= kCubeUploadsPerFrame || !_cubeData) continue;
        int pick = -1;
        for (int p = 1; p < kCubePoolSize; ++p) {
            if (_poolStamp[size_t(p)] == _cubeFrame) continue;
            if (pick < 0 || _poolStamp[size_t(p)] < _poolStamp[size_t(pick)]) pick = p;
        }
        if (pick < 0) continue;
        if (_poolOwner[size_t(pick)] >= 0) _staticPointLights[size_t(_poolOwner[size_t(pick)])].pool = -1;
        const size_t offset = size_t(uploads) * kCubeTexels * sizeof(uint16_t);
        std::memcpy(static_cast<uint8_t*>(staging.contents) + offset, _cubeData + size_t(light.baked) * kCubeTexels,
                    kCubeTexels * sizeof(uint16_t));
        for (NSUInteger face = 0; face < 6; ++face) {
            [blitter() copyFromBuffer:staging
                         sourceOffset:offset + face * kCubeSize * kCubeSize * sizeof(uint16_t)
                    sourceBytesPerRow:kCubeSize * sizeof(uint16_t)
                  sourceBytesPerImage:kCubeSize * kCubeSize * sizeof(uint16_t)
                           sourceSize:MTLSizeMake(kCubeSize, kCubeSize, 1)
                            toTexture:_cubePool
                     destinationSlice:NSUInteger(pick) * 6 + face
                     destinationLevel:0
                    destinationOrigin:MTLOriginMake(0, 0, 0)];
        }
        ++uploads;
        _poolOwner[size_t(pick)] = index;
        _poolStamp[size_t(pick)] = _cubeFrame;
        light.pool = pick;
        _lightVolumes[k].params.y = pick * 6;
        _lightVolumes[k].params.z = 1;
    }
    std::vector<int> slots;
    if (_actors) {
        for (size_t k = 0; k < _lightVolumes.size() && slots.size() < size_t(kCubeSlotCount); ++k) {
            const simd_float4 l = _lightVolumes[k].position_range;
            if (l.w <= kCubeMinRange || l.w >= kCubeMaxRange) continue;
            bool near = _lightVolumes[k].params.w != 0;
            for (const gp::Actor& actor : _actors->actors) {
                if (near) break;
                if (actor.hidden) continue;
                const gp::Vec3& a = actor.transform.position;
                const float dx = a.x - l.x, dy = a.y + 90.0f - l.y, dz = a.z - l.z;
                const float reach = l.w + 150.0f;
                if (dx * dx + dy * dy + dz * dz < reach * reach) {
                    near = true;
                    break;
                }
            }
            if (near) slots.push_back(int(k));
        }
    }
    for (size_t i = 0; i < slots.size(); ++i) {
        const LightVolume& light = _lightVolumes[size_t(slots[i])];
        const NSUInteger source = light.params.z == 1 ? NSUInteger(light.params.y) : 0;
        [blitter() copyFromTexture:_cubePool
                       sourceSlice:source
                       sourceLevel:0
                         toTexture:_cubeSlots
                  destinationSlice:i * 6
                  destinationLevel:0
                        sliceCount:6
                        levelCount:1];
    }
    if (blit) [blit endEncoding];
    if (slots.empty()) return;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = _cubeSlots;
    pass.depthAttachment.loadAction = MTLLoadActionLoad;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    pass.renderTargetArrayLength = NSUInteger(kCubeSlotCount) * 6;
    id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:"light cubes"];
    [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
    [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
    [encoder setDepthStencilState:_shadowDepth];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setDepthClipMode:MTLDepthClipModeClamp];
    tPass.shadow = true;
    tPass.cube = true;
    tPass.faces = 6;
    uint32_t bones = 0;
    uint32_t cursor = 0;
    const uint32_t limit = uint32_t(_cubeBoneBuffers[_frameIndex].length / 48);
    id<MTLBuffer> instances = _cubeFrameInstances[_frameIndex];
    for (size_t i = 0; i < slots.size(); ++i) {
        LightVolume& light = _lightVolumes[size_t(slots[i])];
        const CubeCaster caster{simd_make_float4(light.position_range.xyz, light.position_range.w), simd_make_int4(int(i) * 6, 0, 0, 0)};
        [encoder setVertexBytes:&caster length:sizeof(caster) atIndex:6];
        [encoder setFragmentBytes:&caster length:sizeof(caster) atIndex:6];
        if (light.params.w != 0 && instances) {
            const simd_float3 c = light.position_range.xyz;
            const float range = light.position_range.w;
            gp::Aabb area;
            area.extend(gp::Vec3{c.x - range, c.y - range, c.z - range});
            area.extend(gp::Vec3{c.x + range, c.y + range, c.z + range});
            std::vector<uint32_t> none;
            std::vector<ObjectDraw> draws;
            [self collectCasters:[self sphereFrustum:c radius:range]
                            area:area
                         exclude:c
                           world:false
                          ranges:none
                           draws:draws
                          buffer:instances
                          cursor:cursor];
            [self drawObjects:draws pass:ObjectPass::Opaque encoder:encoder instanceBuffer:instances];
        }
        bones = [self drawActorsWithFrustum:[self sphereFrustum:light.position_range.xyz radius:light.position_range.w]
                                    encoder:encoder
                                 boneBuffer:_cubeBoneBuffers[_frameIndex]
                                  firstBone:bones
                                  boneLimit:limit];
        light.params.y = int(i) * 6;
        light.params.z = 0;
    }
    tPass.faces = 1;
    tPass.cube = false;
    tPass.shadow = false;
    [encoder endEncoding];
}

- (void)clearCubePool {
    if (!_cubePool) return;
    std::vector<uint16_t> ones(kCubeTexels, 0xFFFF);
    id<MTLBuffer> buffer = [_device newBufferWithBytes:ones.data() length:ones.size() * sizeof(uint16_t) options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> commands = [_queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    for (NSUInteger face = 0; face < 6; ++face) {
        [blit copyFromBuffer:buffer
                sourceOffset:face * kCubeSize * kCubeSize * sizeof(uint16_t)
           sourceBytesPerRow:kCubeSize * sizeof(uint16_t)
         sourceBytesPerImage:kCubeSize * kCubeSize * sizeof(uint16_t)
                  sourceSize:MTLSizeMake(kCubeSize, kCubeSize, 1)
                   toTexture:_cubePool
            destinationSlice:face
            destinationLevel:0
           destinationOrigin:MTLOriginMake(0, 0, 0)];
    }
    [blit endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
}

- (void)bakeLightCubes:(const gp::World&)world {
    _staticPointLights.clear();
    _cubeData = nullptr;
    _cubeMemory.clear();
    if (_cubeMap) {
        munmap(_cubeMap, _cubeMapSize);
        _cubeMap = nullptr;
    }
    std::fill(_poolOwner.begin(), _poolOwner.end(), -1);
    std::fill(_poolStamp.begin(), _poolStamp.end(), 0);
    if (!_deferred) return;
    for (const gp::Vob& vob : world.vobs) {
        if (!vob.light.present || !vob.light.is_static || vob.light.range <= 0) continue;
        StaticPointLight light;
        light.position = simd_make_float3(vob.transform.position.x, vob.transform.position.y, vob.transform.position.z);
        light.info = vob.light;
        _staticPointLights.push_back(light);
    }
    if (!_cubeSlots || !_cubePool || !_cubeWorldPipeline || !_cubeObjectPipeline) return;
    std::vector<size_t> eligible;
    uint64_t key = 1469598103934665603ull ^ _lightmapCacheKey ^ (uint64_t(kCubeVersion) << 56);
    auto mix = [&key](uint64_t v) { key = (key ^ v) * 1099511628211ull; };
    for (size_t i = 0; i < _staticPointLights.size(); ++i) {
        const StaticPointLight& light = _staticPointLights[i];
        if (light.info.range <= kCubeMinRange || light.info.range >= kCubeMaxRange) continue;
        eligible.push_back(i);
        uint32_t bits[4];
        std::memcpy(bits, &light.position, sizeof(float) * 3);
        std::memcpy(bits + 3, &light.info.range, sizeof(float));
        for (uint32_t b : bits) mix(b);
    }
    for (size_t e = 0; e < eligible.size(); ++e) _staticPointLights[eligible[e]].baked = int32_t(e);
    if (eligible.empty()) return;
    std::string path;
    if (!_lightmapCachePath.empty()) {
        path = _lightmapCachePath;
        const std::string suffix = ".lightmaps";
        if (path.size() > suffix.size() && path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
            path.resize(path.size() - suffix.size());
        }
        path += ".lightcubes";
    }
    const size_t bytes = eligible.size() * kCubeTexels * sizeof(uint16_t);
    auto map = [&]() {
        const int fd = open(path.c_str(), O_RDONLY);
        if (fd < 0) return false;
        CubeHeader header{};
        const bool valid = read(fd, &header, sizeof(header)) == ssize_t(sizeof(header)) && header.magic == kCubeMagic &&
                           header.version == kCubeVersion && header.key == key && header.count == eligible.size() &&
                           header.texels == kCubeTexels;
        if (!valid) {
            close(fd);
            return false;
        }
        void* mapped = mmap(nullptr, sizeof(header) + bytes, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (mapped == MAP_FAILED) return false;
        _cubeMap = mapped;
        _cubeMapSize = sizeof(header) + bytes;
        _cubeData = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped) + sizeof(header));
        return true;
    };
    if (!path.empty() && map()) {
        NSLog(@"GothicPort: light cubes from cache: %zu", eligible.size());
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    _cubeMemory.assign(eligible.size() * kCubeTexels, 0xFFFF);
    const NSUInteger faceBytes = kCubeSize * kCubeSize * sizeof(uint16_t);
    id<MTLBuffer> readback = [_device newBufferWithLength:NSUInteger(kCubeSlotCount) * 6 * faceBytes
                                                  options:MTLResourceStorageModeShared];
    FrameUniforms frame{};
    std::vector<uint32_t> ranges;
    std::vector<ObjectDraw> draws;
    size_t next = 0;
    while (next < eligible.size()) {
        id<MTLCommandBuffer> commands = [_queue commandBuffer];
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = _cubeSlots;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.clearDepth = 1.0;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.renderTargetArrayLength = NSUInteger(kCubeSlotCount) * 6;
        id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder setVertexBytes:&frame length:sizeof(frame) atIndex:1];
        [encoder setFragmentSamplerState:_albedoSampler atIndex:0];
        [encoder setDepthStencilState:_shadowDepth];
        [encoder setCullMode:MTLCullModeNone];
        [encoder setDepthClipMode:MTLDepthClipModeClamp];
        tPass.shadow = true;
        tPass.cube = true;
        tPass.faces = 6;
        uint32_t cursor = 0;
        const size_t first = next;
        while (next < eligible.size() && next - first < size_t(kCubeSlotCount)) {
            const StaticPointLight& light = _staticPointLights[eligible[next]];
            const float range = light.info.range;
            const simd_float3 c = light.position;
            gp::Aabb area;
            area.extend(gp::Vec3{c.x - range, c.y - range, c.z - range});
            area.extend(gp::Vec3{c.x + range, c.y + range, c.z + range});
            [self collectCasters:[self sphereFrustum:c radius:range]
                            area:area
                         exclude:c
                           world:true
                          ranges:ranges
                           draws:draws
                          buffer:_cubeInstances
                          cursor:cursor];
            const CubeCaster caster{simd_make_float4(c, range), simd_make_int4(int(next - first) * 6, 0, 0, 0)};
            [encoder setVertexBytes:&caster length:sizeof(caster) atIndex:6];
            [encoder setFragmentBytes:&caster length:sizeof(caster) atIndex:6];
            [self drawWorldRanges:ranges encoder:encoder];
            [self drawObjects:draws pass:ObjectPass::Opaque encoder:encoder instanceBuffer:_cubeInstances];
            ++next;
            if (cursor > kCubeBakeInstances * 3 / 4) break;
        }
        tPass.faces = 1;
        tPass.cube = false;
        tPass.shadow = false;
        [encoder endEncoding];
        const NSUInteger slices = NSUInteger(next - first) * 6;
        id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
        for (NSUInteger slice = 0; slice < slices; ++slice) {
            [blit copyFromTexture:_cubeSlots
                         sourceSlice:slice
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(kCubeSize, kCubeSize, 1)
                            toBuffer:readback
                   destinationOffset:slice * faceBytes
              destinationBytesPerRow:kCubeSize * sizeof(uint16_t)
            destinationBytesPerImage:faceBytes];
        }
        [blit endEncoding];
        [commands commit];
        [commands waitUntilCompleted];
        std::memcpy(_cubeMemory.data() + first * kCubeTexels, readback.contents, slices * faceBytes);
    }
    _cubeData = _cubeMemory.data();
    NSLog(@"GothicPort: light cubes baked: %zu in %d ms", eligible.size(),
          int(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()));
    if (path.empty()) return;
    FILE* file = std::fopen((path + ".tmp").c_str(), "wb");
    if (!file) return;
    const CubeHeader header{kCubeMagic, kCubeVersion, key, uint32_t(eligible.size()), uint32_t(kCubeTexels)};
    const bool written = std::fwrite(&header, sizeof(header), 1, file) == 1 &&
                         std::fwrite(_cubeMemory.data(), 1, bytes, file) == bytes;
    std::fclose(file);
    if (!written || std::rename((path + ".tmp").c_str(), path.c_str()) != 0) {
        std::remove((path + ".tmp").c_str());
        return;
    }
    if (map()) {
        _cubeMemory.clear();
        _cubeMemory.shrink_to_fit();
    }
}

- (void)collectLights:(DynamicLights&)lights frustum:(const Frustum&)frustum {
    _lightInfos.resize(_staticLightCount);
    _lightPositions.resize(_staticLightCount);
    _lightGroups.resize(_staticLightCount);
    _lightCastsStatic.assign(_staticLightCount, 0);
    if (_visualFx) {
        for (const gp::VisualFxLight& light : _visualFx->lights()) {
            if (light.light.range <= 0) continue;
            _lightInfos.push_back(light.light);
            _lightPositions.push_back(light.position);
            _lightGroups.push_back(-1);
            _lightCastsStatic.push_back(light.casts_static ? 1 : 0);
        }
    }
    std::vector<std::pair<float, size_t>> near;
    for (size_t i = 0; i < _lightInfos.size(); ++i) {
        if (![self groupOn:_lightGroups[i]]) continue;
        if (i < _lightOff.size() && _lightOff[i]) continue;
        const gp::Vec3& p = _lightPositions[i];
        const float range = _lightInfos[i].range;
        const float d = simd_distance(simd_make_float3(p.x, p.y, p.z), _position);
        if (d - range > std::min(kLightReach, _farClip)) continue;
        gp::Aabb sphere;
        sphere.extend(gp::Vec3{p.x - range, p.y - range, p.z - range});
        sphere.extend(gp::Vec3{p.x + range, p.y + range, p.z + range});
        if (!intersects(frustum, sphere)) continue;
        near.emplace_back(std::max(d - range, 0.0f), i);
    }
    const size_t count = std::min<size_t>(near.size(), kMaxLights);
    const size_t sorted = std::min<size_t>(near.size(), kMaxLights + 1);
    std::partial_sort(near.begin(), near.begin() + static_cast<long>(sorted), near.end());
    const float cut = near.size() > kMaxLights ? near[kMaxLights].first : std::numeric_limits<float>::max();
    lights.count = simd_make_uint4(static_cast<uint32_t>(count), 0, 0, 0);
    for (size_t k = 0; k < count; ++k) {
        const gp::LightInfo& light = _lightInfos[near[k].second];
        const gp::Vec3& p = _lightPositions[near[k].second];
        const bool smooth = _graphics.smooth_light_animation;
        const float scale =
            animate<float>(light.range_scale, light.range_fps, light.range_smooth || smooth, _time, 1.0f, lerp_float);
        const gp::Vec3 color =
            animate<gp::Vec3>(light.colors, light.color_fps, light.color_smooth || smooth, _time, light.color, lerp_vec);
        const float weight = std::clamp((cut - near[k].first) / kLightSwapMargin, 0.0f, 1.0f) / 255.0f;
        lights.position_range[k] = simd_make_float4(p.x, p.y, p.z, light.range * scale);
        _frameLightIndex[k] = static_cast<uint32_t>(near[k].second);
        lights.color[k] = simd_make_float4(color.x * weight, color.y * weight, color.z * weight, 0);
    }
}

- (void)uploadActorAsset:(const gp::ActorAsset&)asset {
    _actorVertices.push_back([self bufferSharing:asset.mesh.vertices.data()
                                          length:asset.mesh.vertices.size() * sizeof(gp::SkinnedVertex)
                                           owner:_actors]);
    _actorIndices.push_back([self bufferSharing:asset.mesh.indices.data()
                                         length:asset.mesh.indices.size() * sizeof(uint32_t)
                                          owner:_actors]);
    _actorLodIndices.push_back(asset.mesh.lod_indices.empty()
                                   ? nil
                                   : [self bufferSharing:asset.mesh.lod_indices.data()
                                                  length:asset.mesh.lod_indices.size() * sizeof(uint32_t)
                                                   owner:_actors]);
    std::vector<int32_t> groups(asset.mesh.ranges.size(), -1);
    for (size_t g = 0; g < asset.mesh.lod_groups.size(); ++g) {
        const gp::SkinnedLodGroup& group = asset.mesh.lod_groups[g];
        for (uint32_t r = group.first_range; r < group.first_range + group.range_count && r < groups.size(); ++r) {
            groups[r] = int32_t(g);
        }
    }
    _actorRangeGroup.push_back(std::move(groups));
    _bonesPerActor = std::max(_bonesPerActor, asset.hierarchy.nodes.size());
}

- (void)allocateBoneBuffers:(size_t)actorCount {
    _boneActorCapacity = actorCount;
    _boneNodeCapacity = _bonesPerActor;
    const size_t actors = std::max<size_t>(1, actorCount);
    for (auto& buffer : _boneBuffers) {
        buffer = [_device newBufferWithLength:actors * _bonesPerActor * 48 + kDroppedBones * 48
                                      options:MTLResourceStorageModeShared];
    }
    for (auto& buffers : _shadowBoneBuffers) {
        for (auto& buffer : buffers) {
            buffer = [_device newBufferWithLength:actors * _bonesPerActor * 48 + kDroppedBones * 48
                                          options:MTLResourceStorageModeShared];
        }
    }
    for (auto& buffer : _reflectBoneBuffers) {
        buffer = [_device newBufferWithLength:actors * _bonesPerActor * 48 options:MTLResourceStorageModeShared];
    }
    if (_deferred) {
        for (auto& buffer : _cubeBoneBuffers) {
            buffer = [_device newBufferWithLength:(actors * 4 + 64) * _bonesPerActor * 48 options:MTLResourceStorageModeShared];
        }
    }
}

- (void)prepareHeldMorph:(const gp::HeldItem&)held {
    if (held.mesh < 0 || size_t(held.mesh) >= _heldVertices.size()) return;
    const gp::HeldMesh& item = _actors->held_meshes[size_t(held.mesh)];
    if (!held.morph || !held.morph->active() || item.sources.empty()) return;
    FaceBuffers& morph = _heldMorphBuffers[held.morph.get()];
    if (morph.asset != uint32_t(held.mesh) || !morph.buffers[0]) {
        morph.asset = uint32_t(held.mesh);
        for (auto& buffer : morph.buffers) {
            buffer = [self bufferWithBytes:item.mesh.vertices.data() length:item.mesh.vertices.size() * sizeof(gp::SkinnedVertex)];
        }
        morph.frame.fill(0);
    }
    if (morph.frame[_frameIndex] == _frameNumber) return;
    morph.frame[_frameIndex] = _frameNumber;
    held.morph->positions(_facePositions);
    auto* vertices = static_cast<gp::SkinnedVertex*>(morph.buffers[_frameIndex].contents);
    const size_t count = std::min(item.sources.size(), item.mesh.vertices.size());
    for (size_t i = 0; i < count; ++i) {
        const uint32_t source = item.sources[i];
        if (source >= _facePositions.size()) continue;
        vertices[i].weighted_positions[0][0] = _facePositions[source].x;
        vertices[i].weighted_positions[0][1] = _facePositions[source].y;
        vertices[i].weighted_positions[0][2] = _facePositions[source].z;
    }
}

- (id<MTLBuffer>)heldVertexBuffer:(const gp::HeldItem&)held {
    id<MTLBuffer> plain = _heldVertices[size_t(held.mesh)];
    if (!held.morph) return plain;
    const auto morph = _heldMorphBuffers.find(held.morph.get());
    if (morph == _heldMorphBuffers.end() || morph->second.asset != uint32_t(held.mesh)) return plain;
    return morph->second.frame[_frameIndex] == _frameNumber ? morph->second.buffers[_frameIndex] : plain;
}

- (id<MTLBuffer>)actorVertexBuffer:(size_t)index {
    const gp::Actor& actor = _actors->actors[index];
    const gp::ActorAsset& asset = _actors->assets[actor.asset];
    if (!actor.face || !actor.face->active() || !asset.head_morph || asset.head_sources.empty()) {
        return _actorVertices[actor.asset];
    }
    FaceBuffers& face = _faceBuffers[uint32_t(index)];
    if (face.asset != actor.asset || !face.buffers[0]) {
        face.asset = actor.asset;
        for (auto& buffer : face.buffers) {
            buffer = [self bufferWithBytes:asset.mesh.vertices.data() length:asset.mesh.vertices.size() * sizeof(gp::SkinnedVertex)];
        }
        face.frame.fill(0);
    }
    id<MTLBuffer> buffer = face.buffers[_frameIndex];
    if (face.frame[_frameIndex] != _frameNumber) {
        face.frame[_frameIndex] = _frameNumber;
        actor.face->positions(_facePositions);
        auto* vertices = static_cast<gp::SkinnedVertex*>(buffer.contents);
        for (size_t i = 0; i < asset.head_sources.size(); ++i) {
            const uint32_t source = asset.head_sources[i];
            if (source >= _facePositions.size()) continue;
            gp::SkinnedVertex& vertex = vertices[asset.head_first + i];
            vertex.weighted_positions[0][0] = _facePositions[source].x;
            vertex.weighted_positions[0][1] = _facePositions[source].y;
            vertex.weighted_positions[0][2] = _facePositions[source].z;
        }
    }
    return buffer;
}

- (void)switchHeroTo:(uint32_t)index {
    if (!_hero || !_actors || !_simulation || index >= _actors->actors.size()) return;
    gp::Actor& actor = _actors->actors[index];
    const gp::Npc* npc = nullptr;
    for (const gp::Npc& candidate : _simulation->population().npcs) {
        if (candidate.script_instance && _simulation->actor_of_instance(candidate.script_instance) == int32_t(index)) {
            npc = &candidate;
            break;
        }
    }
    const gp::Population& population = _simulation->population();
    if (!npc && population.hero < population.npcs.size()) npc = &population.npcs[population.hero];
    if (!npc) return;
    const float yaw = std::atan2(actor.transform.rotation[2], actor.transform.rotation[8]);
    auto fresh = std::make_unique<gp::HeroController>(_actors->assets[actor.asset], *_vfs, population.movement_of(*npc), actor.scale);
    fresh->set_speed_scale(_heroSpeed);
    if (_heroMeleeMode != gp::WeaponMode::None) fresh->set_weapons(_heroMeleeMode, _heroRangedMode);
    _heroActor = index;
    _heroWorld = std::make_shared<gp::ActorHeroWorld>(_surfaceWorld, _actors, _heroActor, fresh->radius());
    fresh->place(actor, *_heroWorld, yaw);
    if (_simulation->monster_guild(npc->true_guild)) fresh->set_monster(actor);
    _heldWeapon = gp::WeaponMode::None;
    _hero = std::move(fresh);
    _simulation->set_hero(_hero.get(), _heroActor);
    if (_interaction) _interaction->set_hero(uint32_t(_heroActor));
    _focus = gp::FocusPick{};
    _selectedActor = UINT32_MAX;
    _targetLocked = NO;
    _cameraEyeSet = false;
}

- (NSString*)debugState {
    if (!_hero || !_actors || _heroActor >= _actors->actors.size() || !_heroWorld) return @"no hero";
    const gp::Vec3& p = _actors->actors[_heroActor].transform.position;
    return [NSString stringWithFormat:@"%s %.0f %.0f %.0f%@%@", gp::hero_state_name(_hero->status().state), p.x, p.y, p.z,
                                      _interaction && _interaction->busy() ? @" busy" : @"", _heroFlying ? @" fly" : @""];
}

- (void)teleportHeroX:(float)x y:(float)y z:(float)z yaw:(float)degrees {
    if (!_hero || !_actors || _heroActor >= _actors->actors.size() || !_heroWorld) return;
    gp::Actor& actor = _actors->actors[_heroActor];
    actor.transform.position = gp::Vec3{x, y + 100.0f, z};
    _yaw = degrees * kDegrees;
    _hero->place(actor, *_heroWorld, _yaw);
    _lookYaw = _yaw;
    _cameraEyeSet = false;
}

- (float)clockMinutes {
    return _clockMinutes;
}

- (void)setClockMinutes:(float)minutes {
    const float clamped = std::clamp(minutes, 0.0f, 1439.0f);
    if (_simulation) {
        const int total = int(clamped);
        _simulation->set_time(total / 60, total % 60);
    }
    _clockMinutes = clamped;
}

- (void)setEffect:(NSInteger)effect off:(BOOL)off {
    const uint32_t bit = 1u << uint32_t(effect);
    _effectOff = off ? (_effectOff | bit) : (_effectOff & ~bit);
}

- (BOOL)effectOff:(NSInteger)effect {
    return (_effectOff & (1u << uint32_t(effect))) != 0;
}

- (void)rebindHero {
    if (!_hero || !_actors || !_simulation || _heroActor >= _actors->actors.size()) return;
    gp::Actor& actor = _actors->actors[_heroActor];
    const gp::Population& population = _simulation->population();
    if (population.hero >= population.npcs.size()) return;
    auto fresh = std::make_unique<gp::HeroController>(_actors->assets[actor.asset], *_vfs,
                                                      population.movement_of(population.npcs[population.hero]), actor.scale);
    fresh->adopt(*_hero, actor);
    _hero = std::move(fresh);
    _heroWorld = std::make_shared<gp::ActorHeroWorld>(_surfaceWorld, _actors, _heroActor, _hero->radius());
    _simulation->set_hero(_hero.get(), _heroActor);
}

- (void)syncActorResources {
    if (!_actors || !_vfs) {
        return;
    }
    if (_interaction) {
        for (const gp::DroppedItem& item : _interaction->dropped()) _actors->ensure_held_mesh(*_vfs, item.visual, 0);
    }
    if (_simulation) {
        for (const gp::NpcSimulation::Arrow& arrow : _simulation->arrows()) _actors->ensure_held_mesh(*_vfs, arrow.visual, 0);
    }
    while (_actorVertices.size() < _actors->assets.size()) [self uploadActorAsset:_actors->assets[_actorVertices.size()]];
    if (_actors->actors.size() > _boneActorCapacity || _bonesPerActor > _boneNodeCapacity) {
        [self allocateBoneBuffers:_actors->actors.size() + kBoneActorSlack];
        for (auto& buffer : _pointBoneBuffers) {
            buffer = [_device newBufferWithLength:kPointActorCapacity * _bonesPerActor * 48 options:MTLResourceStorageModeShared];
        }
        for (auto& slot : _pointSlots) slot = PointSlot{};
    }
    const size_t texture_count = _textureNames.size();
    while (_actorMaterialCount < _actors->materials.size()) {
        _materials.push_back(
            make_material_state(_actors->materials[_actorMaterialCount], _textureSlots, _textureNames, *_vfs));
        ++_actorMaterialCount;
    }
    if (_textureNames.size() > texture_count) {
        _textures.resize(_textureNames.size(), nil);
        std::vector<std::string> fresh(_textureNames.begin() + static_cast<long>(texture_count), _textureNames.end());
        _relief.resize(_textureNames.size(), nil);
        _textureCutout.resize(_textureNames.size(), 1);
        [self loadTextures:fresh first:static_cast<uint32_t>(texture_count) generation:_generation relief:{}];
    }
    while (_heldVertices.size() < _actors->held_meshes.size()) {
        const gp::SkinnedMesh& mesh = _actors->held_meshes[_heldVertices.size()].mesh;
        _heldVertices.push_back([self bufferWithBytes:mesh.vertices.data()
                                               length:mesh.vertices.size() * sizeof(gp::SkinnedVertex)]);
        _heldIndices.push_back([self bufferWithBytes:mesh.indices.data() length:mesh.indices.size() * sizeof(uint32_t)]);
    }
}

- (void)loadTextures:(std::vector<std::string>)names
               first:(uint32_t)first
          generation:(uint64_t)generation
              relief:(std::vector<uint8_t>)relief {
    const auto vfs = _vfs;
    id<MTLDevice> device = _device;
    const bool bc = _bcSupported;
    const bool astc = _astcSupported;
    _texturesWanted += names.size();
    __weak WorldRenderer* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        auto stats = std::make_shared<std::array<std::atomic<uint64_t>, 3>>();
        for (auto& value : *stats) value = 0;
        std::atomic<uint64_t>& reliefBytes = (*stats)[0];
        std::atomic<uint64_t>& reliefCount = (*stats)[1];
        std::atomic<uint64_t>& reliefMicros = (*stats)[2];
        dispatch_apply(names.size(), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t item) {
            const uint32_t index = uint32_t(item);
            const uint32_t slot = first + index;
            gp::Image generated;
            bool synthetic = false;
            try {
                synthetic = gp::generated_texture(names[index], generated);
            } catch (const std::bad_alloc&) {
                NSLog(@"GothicPort: out of memory for %s", names[index].c_str());
            }
            const auto data = synthetic ? std::span<const std::byte>{} : vfs->read(names[index]);
            id<MTLTexture> texture = synthetic ? make_rgba_texture(device, generated) : make_texture(device, data, bc, astc);
            if (!texture) {
                NSLog(@"GothicPort: texture failed %s (%zu bytes)", names[index].c_str(), data.size());
                dispatch_async(dispatch_get_main_queue(), ^{
                    WorldRenderer* missing = weakSelf;
                    if (missing && missing->_generation == generation) ++missing->_texturesDone;
                });
                return;
            }
            const bool cutout = synthetic || gp::ztex_has_cutout(data);
            id<MTLTexture> bumps = nil;
            if (slot < relief.size() && relief[slot] && !synthetic) {
                const double reliefStart = CACurrentMediaTime();
                gp::Image albedo;
                if (gp::decode_ztex(data, albedo, 0)) {
                    const gp::Image map = gp::relief_map(albedo);
                    if (map.width > 0) {
                        bumps = make_rgba_texture(device, map);
                        reliefBytes += map.rgba.size() * 4 / 3;
                        ++reliefCount;
                    }
                }
                reliefMicros += uint64_t((CACurrentMediaTime() - reliefStart) * 1e6);
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                WorldRenderer* strongSelf = weakSelf;
                if (!strongSelf || strongSelf->_generation != generation) {
                    return;
                }
                strongSelf->_textures[slot] = texture;
                if (slot < strongSelf->_textureCutout.size()) strongSelf->_textureCutout[slot] = cutout ? 1 : 0;
                if (bumps && slot < strongSelf->_relief.size()) strongSelf->_relief[slot] = bumps;
                ++strongSelf->_texturesLoaded;
                ++strongSelf->_texturesDone;
            });
        });
        if (reliefCount > 0) {
            NSLog(@"GothicPort: relief maps %llu, %.1f MB, %.0f ms", (unsigned long long)reliefCount.load(), double(reliefBytes.load()) / 1048576.0,
                  double(reliefMicros.load()) / 1000.0);
        }
    });
}

- (NSString*)actionIcon {
    if (self.heroMonster) return @"bite";
    if (_hero && _hero->weapon() == gp::WeaponMode::Fist) return @"fist-attack";
    if (self.heroMagic) return @"cast";
    if (self.heroArmed) return @"attack";
    if (!_interaction) return @"action";
    switch (_interaction->resolve(_focus).kind) {
        case gp::ActionKind::Talk: return @"talk";
        case gp::ActionKind::Loot: return @"action";
        case gp::ActionKind::Plunder: return @"action";
        case gp::ActionKind::Take: return @"action";
        case gp::ActionKind::Use: return @"action";
        default: return @"action";
    }
}

- (BOOL)heroStanding {
    if (!_heroMode || !_hero) return YES;
    const gp::HeroState state = _hero->status().state;
    return state == gp::HeroState::Stand || state == gp::HeroState::Turn;
}

- (BOOL)heroRunning {
    return _heroMode && _hero && _hero->status().state == gp::HeroState::Move ? YES : NO;
}

- (BOOL)heroAttacking {
    return _heroMode && _hero && _hero->status().state == gp::HeroState::Attack ? YES : NO;
}

- (BOOL)heroMagic {
    return _hero && _hero->weapon() == gp::WeaponMode::Magic ? YES : NO;
}

- (BOOL)heroMonster {
    return _hero && _hero->monster() ? YES : NO;
}

- (BOOL)heroArmed {
    return _hero && _hero->weapon() != gp::WeaponMode::None ? YES : NO;
}

- (float)textureProgress {
    if (_texturesWanted == 0) return 0.0f;
    return std::min(1.0f, float(_texturesDone) / float(_texturesWanted));
}

- (void)addLookDelta:(simd_float2)delta {
    _lookDelta += delta;
}

- (void)setModelDetail:(float)modelDetail {
    _sky.model_detail = modelDetail;
    _lodModifier = gp::lod_strength_modifier(modelDetail);
}

- (void)setSightValue:(NSInteger)sightValue {
    _sky.sight_value = int(sightValue);
    _sightScale = gp::sight_scale(_sky.sight_value) * _graphics.view_distance;
}

- (void)setupVisualFx {
    if (!_effects || !_effects->visual_fx || !_simulator) return;
    _visualFx = std::make_unique<gp::VisualFxSystem>(*_effects->visual_fx, *_effects, *_simulator, _effects->light_presets);
    _visualFxCamera = std::make_shared<gp::Transform>();
    gp::VisualFxHost& host = _visualFx->host();
    std::shared_ptr<gp::ActorScene> actors = _actors;
    std::shared_ptr<const gp::StaticLight> collision = _collision;
    std::shared_ptr<gp::Transform> camera = _visualFxCamera;
    host.actor_transform = [actors](int32_t index, gp::Transform& out) {
        if (!actors || index < 0 || size_t(index) >= actors->actors.size()) return false;
        const gp::Actor& actor = actors->actors[size_t(index)];
        const gp::ActorAsset& asset = actors->assets[actor.asset];
        const float root = asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
        out = actor.transform;
        out.position.y += root * actor.scale.y;
        return true;
    };
    host.actor_node = [actors](int32_t index, const std::string& node, gp::Transform& out) {
        if (!actors || index < 0 || size_t(index) >= actors->actors.size()) return false;
        const gp::Actor& actor = actors->actors[size_t(index)];
        const gp::ActorAsset& asset = actors->assets[actor.asset];
        const int found = asset.hierarchy.find(node);
        if (found < 0) return false;
        const auto pose = gp::actor_pose(asset, actor);
        if (size_t(found) >= pose.size()) return false;
        const gp::Matrix4& m = pose[size_t(found)];
        const auto& r = actor.transform.rotation;
        const gp::Vec3& k = actor.scale;
        const gp::Vec3& p = actor.transform.position;
        gp::Matrix4 world;
        world.m = {r[0] * k.x, r[1] * k.y, r[2] * k.z, p.x, r[3] * k.x, r[4] * k.y, r[5] * k.z, p.y,
                   r[6] * k.x, r[7] * k.y, r[8] * k.z, p.z, 0,          0,          0,          1};
        const gp::Matrix4 w = world * m;
        out.position = w.translation();
        for (int row = 0; row < 3; ++row) {
            gp::Vec3 axis{w.m[size_t(row * 4)], w.m[size_t(row * 4 + 1)], w.m[size_t(row * 4 + 2)]};
            out.rotation[size_t(row * 3)] = axis.x;
            out.rotation[size_t(row * 3 + 1)] = axis.y;
            out.rotation[size_t(row * 3 + 2)] = axis.z;
        }
        for (int c = 0; c < 3; ++c) {
            const float x = out.rotation[size_t(c)], y = out.rotation[size_t(3 + c)], z = out.rotation[size_t(6 + c)];
            const float l = std::sqrt(x * x + y * y + z * z);
            if (l <= 0) continue;
            out.rotation[size_t(c)] = x / l;
            out.rotation[size_t(3 + c)] = y / l;
            out.rotation[size_t(6 + c)] = z / l;
        }
        return true;
    };
    host.actor_bounds = [actors](int32_t index, gp::Aabb& world, gp::Aabb& local) {
        if (!actors || index < 0 || size_t(index) >= actors->actors.size()) return false;
        const gp::Actor& actor = actors->actors[size_t(index)];
        const gp::ActorAsset& asset = actors->assets[actor.asset];
        local = asset.hierarchy.bbox;
        if (local.empty()) return false;
        const float root = asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
        world = gp::Aabb{};
        for (int c = 0; c < 8; ++c) {
            const gp::Vec3 corner{(c & 1) ? local.max.x : local.min.x, ((c & 2) ? local.max.y : local.min.y) + root,
                                  (c & 4) ? local.max.z : local.min.z};
            world.extend(actor.transform.apply(corner));
        }
        return true;
    };
    host.actors_in_box = [actors](const gp::Aabb& box, std::vector<int32_t>& out) {
        if (!actors) return;
        for (size_t i = 0; i < actors->actors.size(); ++i) {
            const gp::Vec3& p = actors->actors[i].transform.position;
            if (p.x >= box.min.x - 200 && p.x <= box.max.x + 200 && p.y >= box.min.y - 300 && p.y <= box.max.y + 300 &&
                p.z >= box.min.z - 200 && p.z <= box.max.z + 200) {
                out.push_back(int32_t(i));
            }
        }
    };
    host.trace = [collision](const gp::Vec3& from, const gp::Vec3& to, gp::Vec3& hit, gp::Vec3& normal) {
        return collision && collision->trace(from, to, hit, normal);
    };
    host.camera = [camera]() { return *camera; };
    if (_simulation) _simulation->set_visual_fx(_visualFx.get());
}

- (gp::VisualFxSystem*)visualFx {
    return _visualFx.get();
}

- (void)updateVisualFx:(float)dt {
    if (!_visualFx) return;
    const simd_float3 forward = [self forward];
    const simd_float3 right = simd_make_float3(std::cos(_yaw), 0, -std::sin(_yaw));
    const simd_float3 up = simd_cross(forward, right);
    gp::Transform& camera = *_visualFxCamera;
    camera.position = gp::Vec3{_position.x, _position.y, _position.z};
    camera.rotation = {right.x, up.x, forward.x, right.y, up.y, forward.y, right.z, up.z, forward.z};
    _visualFx->update(dt);
}

- (simd_float3)forward {
    return simd_make_float3(std::sin(_yaw) * std::cos(_pitch), std::sin(_pitch), std::cos(_yaw) * std::cos(_pitch));
}

- (gp::HeroInput)heroInput {
    gp::HeroInput input;
    if (_cutsceneFrozen || (_simulation && _simulation->mod_camera_lock())) return input;
    simd_float2 stickInput = _moveInput;
    if (_scriptStick.z > 0.5f) stickInput = simd_make_float2(_scriptStick.x, _scriptStick.y);
    const float length = simd_length(stickInput);
    const bool tank = !_enhancedControls && _hero;
    if (!tank && length > 0.02f) {
        const simd_float2 stick = stickInput / std::max(length, 1.0f);
        const float heading = _lookYaw;
        const simd_float3 ahead = simd_make_float3(std::sin(heading), 0, std::cos(heading));
        const simd_float3 right = simd_make_float3(std::cos(heading), 0, -std::sin(heading));
        const simd_float3 move = ahead * -stick.y + right * stick.x;
        if (simd_length(move) > 0.0f) input.move = gp::Vec2{move.x, move.z};
        const float magnitude = std::min(length, 1.0f);
        const double now = CACurrentMediaTime();
        const bool wanted = _heroRunning ? magnitude > kHeroRunDrop : magnitude > kHeroRunRaise;
        if (wanted != _heroRunning && now - _heroGaitTime > kHeroGaitHold) {
            _heroRunning = wanted;
            _heroGaitTime = now;
        }
        input.run = _heroRunning;
        input.sneak = self.heroSneak;
    }
    input.facing = _lookYaw;
    if (tank) {
        input.tank = true;
        input.facing = _hero->yaw();
        const float dt = _lastDelta;
        const gp::WeaponMode mode = _hero->weapon();
        const bool armed = mode != gp::WeaponMode::None;
        const bool sneak = self.heroSneak;
        const float x = std::clamp(stickInput.x, -1.0f, 1.0f);
        const float y = std::clamp(-stickInput.y, -1.0f, 1.0f);
        const float most = std::max(std::fabs(x), std::fabs(y));
        const bool active = most > kStickActive;
        const float side = armed ? kStickArmedSector : kStickTurnSector;
        const float level = armed ? kStickArmedSector : kStickLevelSector;
        const float theta = std::fabs(std::atan2(x, y)) / kDegrees;
        const float sector = theta < 90.0f ? theta : theta - 90.0f;
        const float vertical = std::min(theta, 180.0f - theta);
        _stickActiveTime = active ? _stickActiveTime + dt : 0.0f;
        const bool settled = _stickActiveTime > kStickSettle;
        const double now = CACurrentMediaTime();
        const bool wants[4] = {settled && y > 0 && sector <= 90.0f - level, settled && y <= 0 && sector >= level,
                               active && x < 0 && vertical > side, active && x > 0 && vertical > side};
        bool held[4];
        for (int i = 0; i < 4; ++i) {
            const int opposite = i ^ 1;
            held[i] = wants[i] && !_stickHeld[opposite] && now - _stickReleased[opposite] > kStickFlip;
        }
        for (int i = 0; i < 4; ++i) {
            if (_stickHeld[i] && !held[i]) _stickReleased[i] = now;
            _stickHeld[i] = held[i];
        }
        const bool slow = settled && std::fabs(x) < kStickRun && std::fabs(y) < kStickRun;
        const bool levelSide = active && std::fabs(theta - 90.0f) < level;
        const bool strafe = (armed || sneak) && levelSide && (held[2] || held[3]);
        const float heading = _hero->yaw();
        const simd_float3 ahead = simd_make_float3(std::sin(heading), 0, std::cos(heading));
        const simd_float3 right = simd_make_float3(std::cos(heading), 0, -std::sin(heading));
        simd_float3 move = simd_make_float3(0, 0, 0);
        if (held[0]) move += ahead;
        if (held[1]) move -= ahead;
        if (strafe) move += held[3] ? right : -right;
        if (simd_length(move) > 0.0f) input.move = gp::Vec2{move.x, move.z};
        input.run = !slow;
        input.sneak = sneak;
        const bool cameraTurns = _cameraMode == "CAMMODINVENTORY" || _cameraMode == "CAMMODDEATH";
        const float swipe = cameraTurns ? 0.0f : [self swipeTurn:_lookDelta.x dt:dt];
        const float stickTurn = (held[2] || held[3]) && !strafe && !_lookActive ? x : 0.0f;
        const float keyTurn = std::clamp(_keyTurn, -1.0f, 1.0f) * (armed ? 2.0f : 1.0f);
        const float mouseTurn = cameraTurns ? 0.0f : _mouseTurn;
        _mouseTurn = 0.0f;
        input.turn = swipe + stickTurn * kStickTurnRate * dt * kDegrees + keyTurn * kKeyTurnRate * dt * kDegrees +
                     mouseTurn * kDegrees;
        input.turn_animated = keyTurn != 0.0f || std::fabs(mouseTurn) > kMouseTurnAnimated ||
                              std::fabs(stickTurn) * kStickTurnRate > kStickTurnAnimated ||
                              (dt > 0 && std::fabs(swipe) / kDegrees / dt > kSwipeTurnAnimated);
        const bool melee = mode == gp::WeaponMode::Fist || mode == gp::WeaponMode::Melee1H || mode == gp::WeaponMode::Melee2H;
        input.back_jump = melee && held[1] && !slow && !sneak;
    }
    input.jump = _heroJump;
    input.jump_held = _heroJump || self.heroJumpHeld;
    _heroJump = NO;
    input.dive = _heroDive;
    _heroDive = NO;
    input.surface = self.heroSurface;
    const double tapNow = CACurrentMediaTime();
    input.attack = _heroAttack || tapNow < _tapUntil[0];
    input.attack_left = _heroAttackLeft || tapNow < _tapUntil[1];
    input.attack_right = _heroAttackRight || tapNow < _tapUntil[2];
    input.parry = _heroParry || tapNow < _tapUntil[3];
    input.draw_melee = _heroDrawMelee;
    input.draw_ranged = _heroDrawRanged;
    input.draw_magic = _heroDrawMagic;
    _heroDrawMelee = NO;
    _heroDrawRanged = NO;
    _heroDrawMagic = NO;
    input.holster = _heroHolster;
    _heroHolster = NO;
    input.look_pitch = _pitch;
    if (!_enhancedControls && _hero) {
        if (_hero->status().state == gp::HeroState::Dive) {
            const float limit = kDiveSwipeLimit * _lastDelta;
            const float tilt = std::clamp(_lookDelta.y * kDiveSwipe, -limit, limit);
            _diverPitch = std::clamp(_diverPitch - tilt * kDegrees, -kDivePitchLimit * kDegrees, kDivePitchLimit * kDegrees);
        } else {
            _diverPitch = _hero->status().dive_pitch;
        }
        input.look_pitch = _diverPitch;
    }
    const bool stance = input.lock_target || (self.targetHold && self.heroArmed);
    input.lock_target = stance || (_targetLocked && self.heroArmed);
    if (_hero && (_hero->weapon() == gp::WeaponMode::Bow || _hero->weapon() == gp::WeaponMode::Crossbow)) {
        input.aim = stance;
        input.munition = _simulation ? _simulation->has_munition(uint32_t(_heroActor)) : true;
    }
    if (_heroMode && _actors && _heroActor < _actors->actors.size() && _focus.kind == gp::FocusKind::Npc &&
        _focus.index < _actors->actors.size() && _focus.index != _heroActor && [self targetAlive:_focus.index]) {
        input.has_target = true;
        const gp::Actor& focused = _actors->actors[_focus.index];
        input.target = focused.transform.position;
        if (focused.asset < _actors->assets.size()) {
            const gp::ActorAsset& focusedAsset = _actors->assets[focused.asset];
            const float root = focusedAsset.hierarchy.root_translation.y > 0 ? focusedAsset.hierarchy.root_translation.y
                                                                             : focusedAsset.stand_root.y;
            input.target.y += root * focused.scale.y;
        }
        input.target_reach = _simulation ? _simulation->hero_double_fight_range(uint32_t(_focus.index)) : 0.0f;
        if (_simulation) input.parade_direction = _simulation->parade_direction(uint32_t(_heroActor), uint32_t(_focus.index));
    }
    return input;
}

- (void)setHeroFlying:(BOOL)flying {
    _heroFlying = flying;
}

- (void)flyHero:(float)dt {
    gp::Actor& actor = _actors->actors[_heroActor];
    simd_float2 stick = _moveInput;
    if (simd_length(stick) > 1.0f) stick = simd_normalize(stick);
    float yaw = _hero->yaw();
    if (_enhancedControls) {
        yaw = _lookYaw;
    } else {
        yaw += [self swipeTurn:_lookDelta.x dt:dt];
    }
    const simd_float3 right = simd_make_float3(std::cos(_yaw), 0, -std::sin(_yaw));
    const simd_float3 move = ([self forward] * -stick.y + right * stick.x) * kFlySpeed * dt;
    const gp::Vec3& p = actor.transform.position;
    _hero->teleport(actor, gp::Vec3{p.x + move.x, p.y + move.y, p.z + move.z}, yaw);
}

- (float)swipeTurn:(float)points dt:(float)dt {
    const float limit = kTouchTurnLimit * dt;
    float degrees = std::clamp(points * kTouchTurnScale, -limit, limit);
    const bool strafing = !_enhancedControls && std::fabs(_moveInput.x) > kStickSideways;
    const bool armedOrSneaking = self.heroArmed || self.heroSneak;
    if (!armedOrSneaking) {
        degrees *= strafing ? kTouchTurnStrafing : kTouchTurnStanding;
    } else if (!strafing && _lookDelta.y == 0.0f) {
        degrees *= kTouchTurnStanding;
    } else {
        degrees *= kTouchTurnStrafing * 2.0f;
    }
    return degrees * kDegrees;
}

- (simd_float3)cameraAnchor {
    const gp::Actor& actor = _actors->actors[_heroActor];
    gp::Vec3 p = _hero ? _hero->feet(actor) : actor.transform.position;
    if (_interaction && _interaction->busy() && !actor.lock_root && actor.asset < _actors->assets.size()) {
        const gp::ActorAsset& asset = _actors->assets[actor.asset];
        const auto pose = gp::actor_pose(asset, actor);
        if (!pose.empty()) {
            const gp::Vec3 root = pose[0].translation();
            const auto& r = actor.transform.rotation;
            const gp::Vec3 shift{(root.x - asset.stand_root.x) * actor.scale.x, (root.y - asset.stand_root.y) * actor.scale.y,
                                 (root.z - asset.stand_root.z) * actor.scale.z};
            p.x += r[0] * shift.x + r[1] * shift.y + r[2] * shift.z;
            p.y += r[3] * shift.x + r[4] * shift.y + r[5] * shift.z;
            p.z += r[6] * shift.x + r[7] * shift.y + r[8] * shift.z;
        }
    }
    return simd_make_float3(p.x, p.y + kHeroBody * actor.scale.y, p.z);
}

- (float)heroHeadHeight:(simd_float3)anchor {
    const gp::Actor& actor = _actors->actors[_heroActor];
    if (actor.asset >= _actors->assets.size()) return anchor.y + kHeadFallback;
    const gp::ActorAsset& asset = _actors->assets[actor.asset];
    const int head = asset.hierarchy.find("BIP01 HEAD");
    const auto pose = gp::actor_pose(asset, actor);
    if (head < 0 || size_t(head) >= pose.size()) return anchor.y + kHeadFallback;
    const gp::Vec3 h = pose[size_t(head)].translation();
    const auto& r = actor.transform.rotation;
    return actor.transform.position.y + r[3] * h.x * actor.scale.x + r[4] * h.y * actor.scale.y + r[5] * h.z * actor.scale.z +
           (_gothic1 ? 0.0f : kHeadLift);
}

- (float)cameraClearFrom:(simd_float3)from to:(simd_float3)to {
    const gp::Vec3 a{from.x, from.y, from.z};
    const gp::Vec3 b{to.x, to.y, to.z};
    float fraction = 1.0f;
    gp::Vec3 hit;
    gp::Vec3 normal;
    const float length = simd_length(to - from);
    if (_collision && length > 0 && _collision->trace(a, b, hit, normal, true)) {
        fraction = std::min(fraction, simd_length(simd_make_float3(hit.x, hit.y, hit.z) - from) / length);
    }
    float objects = 1.0f;
    if (_objects && _objects->first_hit(a, b, objects)) fraction = std::min(fraction, objects);
    return fraction;
}

- (BOOL)cameraBlockedFrom:(simd_float3)from to:(simd_float3)to {
    return [self cameraClearFrom:from to:to] < 1.0f;
}

- (simd_float3)pullCameraFrom:(simd_float3)from to:(simd_float3)to {
    const simd_float3 ray = to - from;
    const float length = simd_length(ray);
    if (!_camera.collision || length < 1.0f) return to;
    const float reach = length + kCameraMargin;
    const simd_float3 direction = ray / length;
    const float fraction = [self cameraClearFrom:from to:from + direction * reach];
    if (fraction >= 1.0f) return to;
    const float clear = fraction * reach;
    return clear < kCameraMargin ? from : from + direction * (clear - kCameraMargin);
}

- (simd_float3)lastEyePoint {
    const size_t back = _eyePointTime > kEyePointFresh ? 1 : 2;
    return _eyePoints[(_eyePointNext + kEyePoints - back) % kEyePoints];
}

- (simd_float3)routeCameraTo:(simd_float3)ideal head:(simd_float3)head cut:(BOOL*)cut {
    const simd_float3 eye = _cameraEye;
    const simd_float3 focus = _cameraFocus;
    if (simd_distance(eye, ideal) < 0.01f) return ideal;
    const auto open = [self](simd_float3 from, simd_float3 to) { return [self cameraBlockedFrom:from to:to] == NO; };
    const simd_float3 point = [self lastEyePoint];
    if (!open(eye, ideal)) {
        if (open(head, eye) && open(head, ideal)) return head;
        if (open(focus, eye) && open(focus, ideal)) return focus;
        if (open(point, eye) && open(point, ideal)) return point;
        *cut = YES;
        return ideal;
    }
    if (!open(focus, ideal)) {
        if (open(eye, point) && open(point, ideal)) return point;
        *cut = YES;
        return head;
    }
    return ideal;
}

- (void)followHero:(float)dt {
    const simd_float3 anchor = [self cameraAnchor];
    const simd_float3 lift = simd_make_float3(0, _camera.target_offset_y, 0);
    const bool reset = !_cameraEyeSet || simd_distance(_cameraFocus, anchor) > kCameraReset;
    if (reset) {
        _cameraSmooth = anchor;
        _cameraFocus = anchor + lift;
    } else if (dt > 0) {
        const simd_float3 gap = anchor - _cameraSmooth;
        const float spread = simd_length_squared(gap) / kSmoothSpread;
        const float weight = dt / (kSmoothSamples * kFocusSample) * (4.0f * spread + 1.0f) / (spread + 1.0f);
        _cameraSmooth += gap * (weight / (1.0f + weight));
        const simd_float3 target = _cameraSmooth + lift;
        const simd_float3 view = target - _cameraEye;
        const float viewLength = simd_length(view);
        if (viewLength > 1.0f) {
            const simd_float3 n = view / viewLength;
            const simd_float3 behind = target - _cameraFocus;
            const float along = simd_dot(behind, n);
            const simd_float3 across = behind - n * along;
            float total = simd_length_squared(behind) / kFocusGapScale;
            if (along < 0) total -= kFocusApproach * along;
            const float side = simd_length_squared(across) / kFocusGapScale;
            const float base = dt / (kFocusSamples * kFocusSample);
            const float alongWeight = base * (3.0f * side + 1.0f) / (side + 1.0f);
            const float acrossWeight = base * (total + kFocusAcrossFloor) / (total + kFocusAcrossCap);
            _cameraFocus += n * (along * alongWeight / (1.0f + alongWeight)) + across * (acrossWeight / (1.0f + acrossWeight));
        } else {
            _cameraFocus = target;
        }
        _cameraFocus = [self pullCameraFrom:anchor to:_cameraFocus];
    }
    const simd_float3 focus = _cameraFocus - simd_make_float3(0, (kHeroBody - kHeroTarget) * _actors->actors[_heroActor].scale.y, 0);
    const float wanted =
        std::clamp(_camera.best_range + _cameraZoom, _camera.min_range, std::max(_camera.min_range, _camera.max_range));
    const float offset = _camera.rot_offset_x * kDegrees;
    const float elevation = offset - _lookPitch;
    const simd_float3 back = simd_make_float3(-std::sin(_lookYaw) * std::cos(elevation), std::sin(elevation),
                                              -std::cos(_lookYaw) * std::cos(elevation));
    simd_float3 target = focus + back * wanted;
    const bool diving = !_enhancedControls && _hero && _cameraMode == "CAMMODDIVE";
    const float heading = _hero ? _hero->yaw() : 0.0f;
    const float tilt = _hero ? _hero->status().dive_pitch : 0.0f;
    if (diving) {
        const gp::Vec3& p = _actors->actors[_heroActor].transform.position;
        const simd_float3 body = simd_make_float3(p.x, p.y, p.z);
        const simd_float3 at = simd_make_float3(std::sin(heading) * std::cos(tilt), std::sin(tilt), std::cos(heading) * std::cos(tilt));
        const simd_float3 up = simd_make_float3(-std::sin(heading) * std::sin(tilt), std::cos(tilt), -std::cos(heading) * std::sin(tilt));
        const simd_float3 pivot = body + at * kDivePivot;
        target = pivot + up * kDiveUp - at * (kDiveBack + kDivePivot);
        const float surface = _hero->status().water_surface;
        if (surface <= target.y) {
            const float depth = surface - kDiveSurfaceGap - pivot.y;
            target = pivot + (up * kDiveSurfaceUp - at * kDiveSurfaceBack) * depth;
        }
    }
    simd_float3 ideal = [self pullCameraFrom:_cameraFocus to:target];
    _cameraPulled = simd_distance(ideal, target) > 1.0f;
    const simd_float3 above = simd_make_float3(_cameraFocus.x, [self heroHeadHeight:anchor], _cameraFocus.z);
    const simd_float3 head = [self pullCameraFrom:_cameraFocus to:above];
    if (reset) {
        for (simd_float3& point : _eyePoints) point = ideal;
        _eyePointNext = 0;
        _eyePointTime = 0;
    } else if (dt > 0 && _camera.collision && ![self cameraBlockedFrom:_cameraEye to:head]) {
        _eyePointTime += dt;
        if (_eyePointTime > kEyePointTime) {
            _eyePointTime = 0;
            _eyePoints[_eyePointNext] = head;
            _eyePointNext = (_eyePointNext + 1) % kEyePoints;
        }
    }
    bool shoulder = false;
    BOOL cut = NO;
    const float side = _enhancedControls ? _lookYaw : heading;
    if (!diving && _camera.collision) {
        if (simd_distance(ideal, _cameraFocus) < kShoulderNear) {
            shoulder = true;
            const float rise = kShoulderElevation * kDegrees;
            const simd_float3 over = _cameraFocus + simd_make_float3(-std::sin(side) * std::cos(rise), std::sin(rise),
                                                                     -std::cos(side) * std::cos(rise)) * kShoulderRange;
            ideal = [self cameraBlockedFrom:_cameraFocus to:over] ? head : over;
        } else if (!reset && dt > 0) {
            ideal = [self routeCameraTo:ideal head:head cut:&cut];
        }
    }
    if (reset || cut) {
        _cameraEye = ideal;
        _cameraEyeSet = true;
    } else if (dt > 0) {
        simd_float3 step = ideal - _cameraEye;
        float length = simd_length(step);
        if (length > kEyeReach) {
            step *= kEyeReach / length;
            length = kEyeReach;
        }
        const float span = std::clamp(length / kEyeSpan, 0.0f, 1.0f);
        const float speed = diving ? (_lookActive ? kDiveChaseTouch : kDiveChase) : _camera.velo_trans;
        const bool fight = _cameraMode == "CAMMODMELEE" || _cameraMode == "CAMMODRANGED" || _cameraMode == "CAMMODMAGIC";
        const bool blocked = length > 1.0f && _camera.collision && [self cameraBlockedFrom:_cameraEye to:_cameraFocus];
        const float far = blocked ? std::min(kEyeBlockedCap, speed + kEyeBlockedRaise)
                          : diving ? speed
                                   : std::max(kEyeFloor, speed - (fight ? kEyeFightDrop : kEyeNormalDrop));
        const float rate = speed + (far - speed) * span;
        _cameraEye += step * std::min(1.0f, rate * dt);
    }
    _position = _cameraEye;
    _rotOffsetEased = reset || dt <= 0 ? offset
                                       : _rotOffsetEased + (offset - _rotOffsetEased) * std::min(1.0f, _camera.velo_rot * dt);
    const simd_float3 aim = focus - _position;
    const float aimLength = simd_length(aim);
    const float headGap = simd_distance(head, _cameraEye);
    const float range = simd_distance(_cameraEye, _cameraFocus);
    const float nearest = _camera.min_range;
    _heroFaded = 0;
    if (headGap < nearest && range < std::min(kFadeRange, nearest)) {
        const float share = std::min(headGap / kFadeRange, 1.0f);
        _heroFaded = 1.0f - (std::sin(share * float(M_PI) - float(M_PI) * 0.5f) + 1.0f) * 0.5f;
    }
    if (diving) {
        _yaw = heading;
        _pitch = tilt;
    } else if (shoulder) {
        const simd_float3 ahead = _cameraFocus + simd_make_float3(std::sin(side), 0, std::cos(side)) * kShoulderAhead +
                                  simd_make_float3(0, kShoulderLift, 0) - _cameraEye;
        const float length = simd_length(ahead);
        const float share = dt > 0 && !reset ? std::min(1.0f, _camera.velo_rot * dt) : 1.0f;
        if (length > 1.0f) {
            _yaw += std::remainder(std::atan2(ahead.x, ahead.z) - _yaw, 2.0f * float(M_PI)) * share;
            _pitch += (std::asin(std::clamp(ahead.y / length, -1.0f, 1.0f)) - _pitch) * share;
        }
    } else if (aimLength > 1.0f) {
        _yaw = std::atan2(aim.x, aim.z) + (_lookKey ? _camera.rot_offset_y * kDegrees : 0.0f);
        _pitch = std::asin(std::clamp(aim.y / aimLength, -1.0f, 1.0f)) + _rotOffsetEased;
    }
}

- (bool)cameraMayAlign {
    if (!_hero || !_heroMode || _cutsceneOn || _cutsceneFrozen || _worldHeld || _cameraPulled || self.inventoryOpen) return false;
    if (self.targetHold || _targetLocked || self.heroFlying) return false;
    if (_hero->weapon() != gp::WeaponMode::None || (_interaction && _interaction->busy())) return false;
    if (_simulation && _simulation->transformed()) return false;
    const gp::HeroState state = _hero->status().state;
    if (state != gp::HeroState::Move && state != gp::HeroState::Swim) return false;
    return _cameraMode == "CAMMODNORMAL" || _cameraMode == "CAMMODRUN" || _cameraMode == "CAMMODSWIM";
}

- (void)alignCamera:(float)dt swiped:(BOOL)swiped {
    _alignIdle = swiped ? 0.0f : _alignIdle + dt;
    if (!(dt > 0) || swiped || ![self cameraMayAlign]) {
        _alignRate = 0;
        return;
    }
    const float length = simd_length(_moveInput);
    const float stick = std::min(length, 1.0f);
    const float angle = std::remainder(_hero->yaw() - _lookYaw, 2.0f * float(M_PI)) / kDegrees;
    const float size = std::fabs(angle);
    float wanted = 0;
    if (_alignIdle > kAlignDelay && stick > kAlignStick && size > kAlignDeadZone && size < kAlignLimit) {
        const float forward = std::clamp(-_moveInput.y / length, 0.0f, 1.0f);
        const float share = kAlignSideShare + (1.0f - kAlignSideShare) * forward * forward;
        const float back = std::clamp((kAlignLimit - size) / (kAlignLimit - kAlignFade), 0.0f, 1.0f);
        const float rate = std::min(kAlignGain * (size - kAlignDeadZone), kAlignMaxRate) * stick * share * back;
        wanted = angle > 0 ? rate : -rate;
    }
    _alignRate += std::clamp(wanted - _alignRate, -kAlignEase * dt, kAlignEase * dt);
    _lookYaw += _alignRate * kDegrees * dt * std::min(_hero->speed() / kAlignFullSpeed, 1.0f);
}

- (void)updateCamera:(float)dt {
    if (_worldHeld) {
        _lookDelta = simd_make_float2(0, 0);
        _mouseTurn = 0.0f;
    }
    simd_float2 look = simd_make_float2(_lookDelta.x * kLookYaw, _lookDelta.y * kLookPitch);
    _lookDelta = simd_make_float2(0, 0);
    const bool follows = _heroMode && _actors && _heroActor < _actors->actors.size();
    if (follows) {
        _lookSpeed = simd_make_float2(0, 0);
        const bool cameraTurns = _cameraMode == "CAMMODDEATH" || _cameraMode == "CAMMODINVENTORY" ||
                                 _cameraMode.starts_with("CAMMODMOB");
        const float factor = _cameraMode == "CAMMODDEATH"       ? kDeathTurn
                             : _cameraMode == "CAMMODINVENTORY" ? kInventoryTurn
                                                                : 1.0f;
        const float swipe = [self swipeTurn:look.x / kLookYaw dt:dt] * factor;
        if (_enhancedControls) {
            _lookYaw += swipe;
            [self alignCamera:dt swiped:_lookActive || swipe != 0 || look.y != 0];
        } else {
            if (cameraTurns) _cameraAzimuth += swipe;
            if (_hero) _lookYaw = _hero->yaw() + _cameraAzimuth;
        }
        const float rise = std::clamp(kTouchElevationGain * look.y / kLookPitch, -kTouchElevationLimit, kTouchElevationLimit);
        if (_enhancedControls || _cameraMode != "CAMMODDIVE") _lookPitch -= kTouchElevation * dt * rise * kDegrees;
        look = simd_make_float2(0, 0);
    } else if (_lookActive) {
        _lookYaw += look.x;
        _lookPitch -= look.y;
        if (dt > 0) {
            const float blend = std::clamp(dt / kLookTrack, 0.0f, 1.0f);
            _lookSpeed += (look / dt - _lookSpeed) * blend;
            const float speed = simd_length(_lookSpeed);
            if (speed > kLookLimit) _lookSpeed *= kLookLimit / speed;
        }
    } else if (dt > 0) {
        _lookYaw += _lookSpeed.x * dt;
        _lookPitch -= _lookSpeed.y * dt;
        _lookSpeed *= std::exp(-dt / kLookDecay);
        if (simd_length(_lookSpeed) < kLookStop) _lookSpeed = simd_make_float2(0, 0);
    }
    _lookYaw += _scriptMove.y * dt;
    if (follows) {
        [self updateCameraMode];
        const float limit = _camera.rot_offset_x * kDegrees;
        const bool diving = _enhancedControls && _cameraMode == "CAMMODDIVE";
        const float lowest = diving ? -kDiveElevation : _camera.min_elevation;
        const float highest = diving ? kDiveElevation : std::max(_camera.min_elevation, _camera.max_elevation - 1.0f);
        _lookPitch = std::clamp(_lookPitch, limit - highest * kDegrees, limit - lowest * kDegrees);
        if (_cameraMode == "CAMMODFIRSTPERSON") {
            [self placeFirstPerson];
            return;
        }
        [self followHero:dt];
        return;
    }
    _lookPitch = std::clamp(_lookPitch, -kMaxPitch, kMaxPitch);
    const float track = dt > 0 ? 1.0f - std::exp(-dt / kLookFollow) : 1.0f;
    _yaw += (_lookYaw - _yaw) * track;
    _pitch += (_lookPitch - _pitch) * track;
    const simd_float3 right = simd_make_float3(std::cos(_yaw), 0, -std::sin(_yaw));
    const simd_float3 flat = simd_make_float3(std::sin(_yaw), 0, std::cos(_yaw));
    _position += ([self forward] * -_moveInput.y + right * _moveInput.x) * kMoveSpeed * dt + flat * _scriptMove.x * dt;
}

- (void)updateTerrainLod {
    const gp::SceneGeometry& scene = *_scene;
    if (!_lodReady || _lodDistance == 0.0f || _cellCoarse.size() != scene.cells.size()) return;
    const float distance = _lodDistance > 0 ? _lodDistance : std::max(kLodMinimum, kLodShare * _farClip);
    const float margin = std::max(kLodMargin, 0.08f * distance);
    for (size_t c = 0; c < scene.cells.size(); ++c) {
        const float d = distance_to(scene.cells[c].bounds, _position);
        if (_cellCoarse[c] && d < distance - margin) _cellCoarse[c] = 0;
        if (!_cellCoarse[c] && d > distance + margin) _cellCoarse[c] = 1;
    }
}

- (void)appendWorldRanges:(uint32_t)c shadow:(bool)shadow to:(const std::function<void(uint32_t)>&)push {
    const gp::SceneGeometry& scene = *_scene;
    const gp::WorldCell& cell = scene.cells[c];
    const bool lod = _lodReady && _lodDistance != 0.0f && c < _cellCoarse.size();
    const bool coarse = lod && _cellCoarse[c];
    const auto& sectors = scene.world_range_sectors;
    for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count; ++r) {
        if (!shadow && r < sectors.size() && sectors[r] >= 0 && size_t(sectors[r]) < _sectorActive.size() &&
            !_sectorActive[size_t(sectors[r])]) {
            continue;
        }
        if (!coarse || !_rangeTerrain[r]) push(r);
    }
    if (!lod) return;
    const gp::TerrainLod& tables = scene.lod;
    const uint32_t base = static_cast<uint32_t>(scene.world_ranges.size());
    if (coarse) {
        for (uint32_t r = 0; r < tables.coarse_count[c]; ++r) push(base + tables.coarse_first[c] + r);
    }
    if (shadow) return;
    bool mixed = false;
    for (uint32_t other : _cellNeighbors[c]) mixed = mixed || _cellCoarse[other] != _cellCoarse[c];
    if (!mixed) return;
    const uint32_t first = coarse ? tables.coarse_skirt_first[c] : tables.fine_skirt_first[c];
    const uint32_t count = coarse ? tables.coarse_skirt_count[c] : tables.fine_skirt_count[c];
    for (uint32_t r = 0; r < count; ++r) push(base + first + r);
}

- (void)readOcclusion {
    _hizReady = false;
    if (!_hizPipeline || _hizDepth.empty()) return;
    const NSUInteger slot = (_frameIndex + 1) % kFramesInFlight;
    id<MTLTexture> texture = _hiz[slot];
    if (!texture) return;
    std::vector<uint16_t> halves(_hizDepth.size());
    [texture getBytes:halves.data()
          bytesPerRow:kHizWidth * sizeof(uint16_t)
           fromRegion:MTLRegionMake2D(0, 0, kHizWidth, kHizHeight)
          mipmapLevel:0];
    bool any = false;
    for (size_t i = 0; i < halves.size(); ++i) {
        const uint16_t half = halves[i];
        const uint32_t exponent = (half >> 10) & 31u;
        const uint32_t mantissa = half & 1023u;
        const uint32_t bits = exponent == 0 ? 0u : (((half >> 15) & 1u) << 31) | ((exponent + 112u) << 23) | (mantissa << 13);
        std::memcpy(&_hizDepth[i], &bits, 4);
        any = any || _hizDepth[i] > 0.0f;
    }
    _hizView = _hizMatrix[slot];
    _hizReady = any;
}

- (bool)occluded:(const gp::Aabb&)box {
    if (!_hizReady) return false;
    float minX = 1e9f;
    float minY = 1e9f;
    float maxX = -1e9f;
    float maxY = -1e9f;
    float nearest = 0.0f;
    for (int corner = 0; corner < 8; ++corner) {
        const simd_float4 p = simd_make_float4(corner & 1 ? box.max.x : box.min.x, corner & 2 ? box.max.y : box.min.y,
                                               corner & 4 ? box.max.z : box.min.z, 1.0f);
        const simd_float4 c = simd_mul(_hizView, p);
        if (c.w <= kNear) return false;
        const float u = (c.x / c.w * 0.5f + 0.5f) * float(kHizWidth);
        const float v = (0.5f - c.y / c.w * 0.5f) * float(kHizHeight);
        minX = std::min(minX, u);
        maxX = std::max(maxX, u);
        minY = std::min(minY, v);
        maxY = std::max(maxY, v);
        nearest = std::max(nearest, c.z / c.w);
    }
    const int x0 = int(std::ceil(minX));
    const int y0 = int(std::ceil(minY));
    const int x1 = int(std::floor(maxX)) - 1;
    const int y1 = int(std::floor(maxY)) - 1;
    if (x1 < x0 || y1 < y0) return false;
    if (x0 < 0 || y0 < 0 || x1 >= int(kHizWidth) || y1 >= int(kHizHeight)) return false;
    if ((x1 - x0 + 1) * (y1 - y0 + 1) > int(kHizMaxTiles)) return false;
    const float test = nearest + kHizBias;
    for (int y = y0; y <= y1; ++y) {
        const float* row = &_hizDepth[size_t(y) * kHizWidth];
        for (int x = x0; x <= x1; ++x) {
            if (row[x] <= test) return false;
        }
    }
    return true;
}

- (void)cullWithFrustum:(const Frustum&)frustum instanceBuffer:(id<MTLBuffer>)instanceBuffer {
    [self readOcclusion];
    const gp::SceneGeometry& scene = *_scene;
    _visibleWorldRanges[0].clear();
    _visibleWorldRanges[1].clear();
    _reflectRanges.clear();
    [self updateTerrainLod];
    for (uint32_t c = 0; c < scene.cells.size(); ++c) {
        const gp::WorldCell& cell = scene.cells[c];
        const float cellDistance = distance_to(cell.bounds, _position);
        if (cellDistance > _farClip || !intersects(frustum, cell.bounds)) {
            continue;
        }
        const bool mirrored = cellDistance < kReflectReach;
        [self appendWorldRanges:c
                         shadow:false
                             to:[&](uint32_t r) {
                                 const bool opaque = _materials[_drawRanges[r].material].blend == Blend::Opaque;
                                 _visibleWorldRanges[opaque ? 0 : 1].push_back(r);
                                 if (opaque && mirrored) _reflectRanges.push_back(r);
                             }];
    }

    _visibleInstances.clear();
    std::fill(_assetCounts.begin(), _assetCounts.end(), 0);
    std::fill(_roomVisible.begin(), _roomVisible.end(), int8_t(-1));
    _cameraRoom = 0;
    if (_roomIndex) {
        const gp::Vec3 eye{_position.x, _position.y, _position.z};
        gp::Vec3 surface;
        _cameraRoom = _roomIndex->room_at(eye, 300.0f, &surface);
        if (_cameraRoom != 0 && _collision) {
            const gp::Vec3 d{surface.x - eye.x, surface.y - eye.y, surface.z - eye.z};
            const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (length > 10.0f) {
                const float k = (length - 10.0f) / length;
                if (_collision->segment_hits(eye, gp::Vec3{eye.x + d.x * k, eye.y + d.y * k, eye.z + d.z * k})) _cameraRoom = 0;
            }
        }
    }
    _cameraLocationHint = 0;
    if (_roomIndex && _collision) {
        const gp::Vec3 eye{_position.x, _position.y, _position.z};
        gp::Vec3 hit;
        gp::Vec3 normal;
        if (_collision->trace(eye, gp::Vec3{eye.x, eye.y - kCameraSectorTrace, eye.z}, hit, normal)) {
            const uint32_t sector = _roomIndex->room_at(hit, kCameraSectorSnap);
            if (sector != 0) {
                _cameraLocationHint = 1;
                if (sector < _roomOpenings.size()) {
                    for (const gp::Opening& opening : _roomOpenings[sector]) {
                        gp::Aabb box;
                        const gp::Vec3& c = opening.center;
                        const float r = opening.size;
                        box.extend(gp::Vec3{c.x - r, c.y - r, c.z - r});
                        box.extend(gp::Vec3{c.x + r, c.y + r, c.z + r});
                        if (distance_to(box, _position) < _farClip && intersects(frustum, box)) {
                            _cameraLocationHint = 2;
                            break;
                        }
                    }
                }
            }
        }
    }
    auto roomVisible = [&](uint32_t room) {
        if (room == 0 || room >= _roomVisible.size()) return true;
        int8_t& known = _roomVisible[room];
        if (known < 0) {
            known = room == _cameraRoom ? 1 : 0;
            if (!known && room < _roomBounds.size()) {
                const gp::Aabb& b = _roomBounds[room];
                known = !b.empty() && _position.x > b.min.x - kRoomInside && _position.x < b.max.x + kRoomInside &&
                                _position.y > b.min.y - kRoomInside && _position.y < b.max.y + kRoomInside &&
                                _position.z > b.min.z - kRoomInside && _position.z < b.max.z + kRoomInside
                            ? 1
                            : 0;
            }
            for (const gp::Opening& opening : _roomOpenings[room]) {
                if (known) break;
                const gp::Vec3& c = opening.center;
                const simd_float3 d = _position - simd_make_float3(c.x, c.y, c.z);
                const float along = simd_dot(d, simd_make_float3(opening.outward.x, opening.outward.y, opening.outward.z));
                if (simd_length(d) > opening.size * 1.5f && along < 0.0f) continue;
                gp::Aabb box;
                const float r = opening.size;
                box.extend(gp::Vec3{c.x - r, c.y - r, c.z - r});
                box.extend(gp::Vec3{c.x + r, c.y + r, c.z + r});
                if (distance_to(box, _position) < _farClip && intersects(frustum, box)) known = 1;
            }
        }
        return known != 0;
    };
    const bool explain = _watchName && CACurrentMediaTime() - _watchTime > 1.0;
    if (explain) _watchTime = CACurrentMediaTime();
    const char* watch = explain ? _watchName.UTF8String : nullptr;
    auto watched = [&](uint32_t i) {
        return watch && scene.assets[scene.instances[i].asset].name.find(watch) != std::string::npos;
    };
    for (const InstanceBucket& bucket : _instanceBuckets) {
        const float reach = std::max(_farClip, _vobFar * std::max(1.0f, bucket.far_scale)) * bucket.size_factor;
        const bool marked = watch && std::any_of(bucket.instances.begin(), bucket.instances.end(), watched);
        if (0.9375f * distance_to(bucket.positions, _position) > reach || !intersects(frustum, bucket.bounds)) {
            if (marked) NSLog(@"GothicPort: %@ bucket out of reach or frustum", _watchName);
            continue;
        }
        if (distance_to(bucket.bounds, _position) > kOcclusionNear && [self occluded:bucket.bounds]) {
            if (marked) NSLog(@"GothicPort: %@ bucket occluded", _watchName);
            continue;
        }
        for (uint32_t i : bucket.instances) {
            const gp::MeshInstance& instance = scene.instances[i];
            if (i < _instanceHidden.size() && _instanceHidden[i]) continue;
            if (i < _instanceRoom.size() && !roomVisible(_instanceRoom[i])) {
                if (watched(i)) {
                    NSLog(@"GothicPort: %@ %u hidden by room %u, camera room %u", _watchName, i, _instanceRoom[i],
                          _cameraRoom);
                }
                continue;
            }
            const gp::Vec3 offset{instance.rows[3] - _position.x, instance.rows[7] - _position.y,
                                  instance.rows[11] - _position.z};
            const float alpha = gp::vob_render_alpha(gp::approx_length(offset), instance.size_factor, instance.far_scale,
                                                     _farClip, _vobFar, _gothic1);
            if (alpha <= 0 || !intersects(frustum, instance.bounds)) {
                if (watched(i)) NSLog(@"GothicPort: %@ %u faded %.2f or outside the frustum", _watchName, i, alpha);
                continue;
            }
            const uint32_t level = _lodEnabled ? instance_lod(scene, i, _lodView) : 0;
            if (level == gp::kLodHidden) {
                if (watched(i)) NSLog(@"GothicPort: %@ %u hidden by lod", _watchName, i);
                continue;
            }
            if (gp::approx_length(offset) > kOcclusionNear && [self occluded:instance.bounds]) {
                if (watched(i)) NSLog(@"GothicPort: %@ %u occluded", _watchName, i);
                continue;
            }
            if (watched(i)) {
                NSLog(@"GothicPort: %@ %u drawn, alpha %.2f, lod %u, room %u, light %08X", _watchName, i, alpha, level,
                      i < _instanceRoom.size() ? _instanceRoom[i] : 0, instance.light);
            }
            _instanceLevel[i] = static_cast<uint8_t>(level);
            _instanceAlpha[i] = alpha;
            _visibleInstances.push_back(i);
            ++_assetCounts[[self drawKey:i]];
        }
    }
    std::sort(_visibleInstances.begin(), _visibleInstances.end());

    _objectDraws.clear();
    _fadeDraws.clear();
    const auto slotCount = static_cast<uint32_t>(_slotAsset.size());
    std::vector<uint32_t> cursor(_assetCounts.size());
    uint32_t offset = 0;
    for (uint32_t key = 0; key < _assetCounts.size(); ++key) {
        cursor[key] = offset;
        if (_assetCounts[key] > 0) {
            const uint32_t slot = key % slotCount;
            (key < slotCount ? _objectDraws : _fadeDraws)
                .push_back(ObjectDraw{_slotAsset[slot], offset, _assetCounts[key], _slotLevel[slot]});
        }
        offset += _assetCounts[key];
    }
    auto* destination = static_cast<InstanceData*>(instanceBuffer.contents);
    for (uint32_t i : _visibleInstances) {
        InstanceData& data = destination[cursor[[self drawKey:i]]++];
        data = _instanceData[i];
        data.fade.x = _instanceAlpha[i];
        data.fade.z = [self instanceHighlight:i];
    }
}

- (uint32_t)drawKey:(uint32_t)instance {
    const uint32_t slot = _assetSlot[_scene->instances[instance].asset] + _instanceLevel[instance];
    return _instanceAlpha[instance] < 1.0f ? slot + static_cast<uint32_t>(_slotAsset.size()) : slot;
}

- (simd_float4)splitLight:(simd_float4)color sunlit:(simd_float4)sunlit up:(bool)up value:(simd_float4&)light {
    const gp::BakedSun& baked = _scene->baked_sun;
    const simd_float3 luma = simd_make_float3(0.299f, 0.587f, 0.114f);
    const float scale = gp::kVertexLightScale / 255.0f;
    const float amb = (luma.x * baked.ambient.x + luma.y * baked.ambient.y + luma.z * baked.ambient.z) * scale;
    const float sun = (luma.x * baked.sun.x + luma.y * baked.sun.y + luma.z * baked.sun.z) * scale;
    const float lumC = simd_dot(color.xyz, luma);
    const float lumS = simd_dot(sunlit.xyz, luma);
    const float full = std::max(lumS - amb, 0.0f);
    const float facing = std::max(up ? baked.direction.y : 1.0f, 0.18f);
    const float open = std::clamp(full / std::max(sun * facing, 0.001f), 0.0f, 1.0f);
    const float visible = full > 0.001f ? std::clamp((lumC - amb) / full, 0.0f, 1.0f) : 0.0f;
    const simd_float3 ambient = sunlit.xyz * std::clamp(amb / std::max(lumS, 0.001f), 0.0f, 1.0f);
    light = simd_make_float4(simd_mix(color.xyz, ambient, simd_make_float3(_sunFraction, _sunFraction, _sunFraction)), color.w);
    return simd_make_float4(open, visible, 0, 0);
}

- (uint32_t)lodLevel:(uint32_t)instance eye:(simd_float3)eye {
    if (!_lodEnabled || !_scene || instance >= _scene->instances.size()) return 0;
    gp::LodView view = _lodView;
    view.eye = gp::Vec3{eye.x, eye.y, eye.z};
    return instance_lod(*_scene, instance, view);
}

- (void)bindMaterial:(uint32_t)material encoder:(id<MTLRenderCommandEncoder>)encoder {
    [self bindMaterial:material encoder:encoder still:false];
}

- (void)bindMaterial:(uint32_t)material encoder:(id<MTLRenderCommandEncoder>)encoder still:(bool)still {
    [self bindMaterial:material encoder:encoder still:still blend:UINT32_MAX];
}

- (void)bindMaterial:(uint32_t)material
             encoder:(id<MTLRenderCommandEncoder>)encoder
               still:(bool)still
               blend:(uint32_t)blend {
    const MaterialState& state = _materials[material];
    uint32_t slot = state.texture;
    MaterialUniforms uniforms = state.uniforms;
    if (!state.frames.empty() && !still) {
        const float position = static_cast<float>(_time) * state.fps;
        const size_t index = static_cast<size_t>(position) % state.frames.size();
        slot = state.frames[index];
        const uint32_t next = state.frames[(index + 1) % state.frames.size()];
        if (_graphics.smooth_texture_animation && next != slot && next < _textures.size() && _textures[next]) {
            [encoder setFragmentTexture:_textures[next] atIndex:7];
            uniforms.frame.x = position - std::floor(position);
        }
    }
    if (blend < _materials.size() && _graphics.ground_blend) {
        const uint32_t blendSlot = _materials[blend].texture;
        id<MTLTexture> other = blendSlot < _textures.size() ? _textures[blendSlot] : nil;
        if (other) {
            [encoder setFragmentTexture:other atIndex:8];
            uniforms.frame.y = 1.0f;
        }
    }
    id<MTLTexture> texture = slot < _textures.size() ? _textures[slot] : nil;
    [encoder setFragmentTexture:texture ?: _white atIndex:0];
    if (uniforms.relief.x > 0) {
        id<MTLTexture> bumps = slot < _relief.size() ? _relief[slot] : nil;
        if (bumps && _graphics.normal_maps) {
            [encoder setFragmentTexture:bumps atIndex:20];
        } else {
            uniforms.relief.x = 0;
        }
    }
    [encoder setFragmentBytes:&uniforms length:sizeof(MaterialUniforms) atIndex:2];
    [encoder setVertexBytes:&uniforms length:sizeof(MaterialUniforms) atIndex:2];
}

- (void)drawWorldRanges:(const std::vector<uint32_t>&)ranges encoder:(id<MTLRenderCommandEncoder>)encoder {
    [encoder setVertexBuffer:_worldVertices offset:0 atIndex:0];
    int current = -1;
    const bool split = !tPass.shadow && !tPass.reflection && !tPass.prepass;
    tPass.cutout.clear();
    auto draw = [&](uint32_t index, int state) {
        const gp::DrawRange& range = _drawRanges[index];
        if (state != current) {
            current = state;
            [encoder setRenderPipelineState:tPass.prepass    ? _prepassWorldPipeline
                                     : tPass.cube       ? _cubeWorldPipeline
                                     : tPass.shadow     ? (state == kSolidState && _shadowSolidWorldPipeline ? _shadowSolidWorldPipeline : _shadowWorldPipeline)
                                     : tPass.reflection ? _reflectWorldPipeline
                                     : (state == kSolidState ? _worldSolidPipeline : _worldPipelines[state])];
        }
        [self bindMaterial:range.material encoder:encoder still:false blend:range.blend_material];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:range.index_count
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:_worldIndices
                     indexBufferOffset:range.first_index * sizeof(uint32_t)
                         instanceCount:tPass.faces];
        ++_drawCalls;
        _drawnTriangles += range.index_count / 3;
    };
    for (uint32_t index : ranges) {
        const gp::DrawRange& range = _drawRanges[index];
        if (_deepWaterPipeline && split && _materials[range.material].water) continue;
        const int blend = static_cast<int>(_materials[range.material].blend);
        if ((tPass.reflection || tPass.shadow || tPass.prepass) && blend != static_cast<int>(Blend::Opaque)) continue;
        if (tPass.prepass) {
            if (![self cutoutMaterial:range.material]) draw(index, kSolidState);
            continue;
        }
        if (tPass.shadow) {
            draw(index, [self cutoutMaterial:range.material] ? blend : kSolidState);
            continue;
        }
        if (split && blend == static_cast<int>(Blend::Opaque)) {
            if ([self cutoutMaterial:range.material]) {
                tPass.cutout.push_back(index);
                continue;
            }
            draw(index, kSolidState);
            continue;
        }
        draw(index, blend);
    }
    if (!tPass.cutout.empty() && _prepass && !tPass.shadow && !tPass.reflection) [encoder setDepthStencilState:_depthWrite];
    for (uint32_t index : tPass.cutout) draw(index, static_cast<int>(Blend::Opaque));
}

- (void)drawScreenBlend:(id<MTLRenderCommandEncoder>)encoder dt:(float)dt {
    simd_float4 color = simd_make_float4(0, 0, 0, 0);
    bool add = false;
    if (_underwater) {
        color = simd_make_float4(0, kUnderwaterBlend[0], kUnderwaterBlend[1], kUnderwaterBlend[2]);
    } else {
        const simd_float3 sun = simd_normalize(to_simd(_skyFrame.sun_light));
        _sunBlendFade = std::clamp(_sunBlendFade + (sun.y < 0 ? 1.0f : -1.0f) * dt * 1000.0f / kSunBlendFadeMs, 0.0f, 1.0f);
        const float facing = simd_dot(sun, simd_normalize([self forward]));
        if (facing <= 0 || sun.y < gp::kSkyPlanetHidden) return;
        const long glare = std::max(0L, std::lround(std::max(_skyFrame.sun_alpha, 0.0f) * (facing - 0.6f) * kSunBlendScale));
        const long alpha = static_cast<long>((1.0f - _sunBlendFade) * _sunFlareFade * float(glare)) & 0xFF;
        if (alpha < kScreenBlendMinAlpha) return;
        color = simd_make_float4(to_simd(_skyFrame.sun_color), float(alpha) / 255.0f);
        add = true;
    }
    [encoder setRenderPipelineState:add ? _screenBlendAdd : _screenBlendAlpha];
    [encoder setDepthStencilState:_depthAlways];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setFragmentBytes:&color length:sizeof(color) atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

- (NSInteger)cameraLocationHint {
    return _cameraLocationHint;
}

- (void)setWeatherType:(NSInteger)weatherType {
    if (weatherType == _weatherType || _rainWeight > 0) return;
    if (weatherType == 0 && _rainEnabled) {
        const float now = gp::sky_time(_clockMinutes);
        _rainSchedule.force(now, now + kSnowFallSpan);
    }
    _weatherType = weatherType;
    if (_rain) _rain->set_snow(weatherType == 0);
}

- (NSInteger)weatherType {
    return _weatherType;
}

- (float)rainWeight {
    return _rainWeight;
}

- (void)setRainFXWeight:(float)weight duration:(float)duration {
    if (!_rainEnabled) return;
    const float w = std::clamp(weight, 0.0f, 1.0f);
    const float d = std::clamp(duration, 0.0f, 1.0f);
    const float now = gp::sky_time(_clockMinutes);
    const bool lightning = _weatherType == 1 && float(arc4random_uniform(32768)) / 32767.0f > kRainLightningChance;
    _rainSchedule.force(now - w * d, now + (1.0f - w) * d, lightning);
}

- (bool)waterVisible {
    for (uint32_t index : _visibleWorldRanges[1]) {
        if (_materials[_drawRanges[index].material].water) return true;
    }
    return false;
}

- (void)buildWaterProbes {
    _waterProbesBuilt = true;
    const gp::SceneGeometry& scene = *_scene;
    _cellProbe.assign(scene.cells.size(), -1);
    _waterProbes.clear();
    _probeNeighbors.clear();
    std::vector<float> levels;
    std::vector<uint32_t> probeCell;
    for (uint32_t c = 0; c < scene.cells.size(); ++c) {
        const gp::WorldCell& cell = scene.cells[c];
        simd_float4 rect = simd_make_float4(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                                            -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max());
        float level = 0;
        uint32_t count = 0;
        for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count && r < _rangeWater.size(); ++r) {
            if (_rangeWater[r].w < 0.5f || !_materials[_drawRanges[r].material].water) continue;
            if (_materials[_drawRanges[r].material].waterfall) continue;
            const simd_float4 box = _rangeWaterBox[r];
            rect = simd_make_float4(std::min(rect.x, box.x), std::min(rect.y, box.y), std::max(rect.z, box.z), std::max(rect.w, box.w));
            level += _rangeWater[r].y;
            ++count;
        }
        if (count == 0) continue;
        level /= float(count);
        _cellProbe[c] = int32_t(_waterProbes.size());
        WaterProbe probe;
        probe.rect = rect;
        probe.center = simd_make_float4((rect.x + rect.z) * 0.5f, level + kProbeLift, (rect.y + rect.w) * 0.5f, -1.0f);
        _waterProbes.push_back(probe);
        levels.push_back(level);
        probeCell.push_back(c);
    }
    auto grid_key = [](const gp::Aabb& bounds) {
        const gp::Vec3 c = bounds.center();
        const int64_t gx = int64_t(std::floor(c.x / gp::kWorldCellSize));
        const int64_t gz = int64_t(std::floor(c.z / gp::kWorldCellSize));
        return std::pair<int64_t, int64_t>(gx, gz);
    };
    std::map<std::pair<int64_t, int64_t>, uint32_t> grid;
    for (uint32_t c = 0; c < scene.cells.size(); ++c) grid[grid_key(scene.cells[c].bounds)] = c;
    std::vector<std::pair<float, uint32_t>> candidates;
    for (uint32_t p = 0; p < _waterProbes.size(); ++p) {
        const uint32_t c = probeCell[p];
        std::array<int32_t, 8> neighbors;
        neighbors.fill(-1);
        size_t n = 0;
        bool content = scene.cells[c].bounds.max.y > levels[p] + kProbeContent;
        const auto [gx, gz] = grid_key(scene.cells[c].bounds);
        for (int64_t dz = -1; dz <= 1; ++dz) {
            for (int64_t dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dz == 0) continue;
                const auto found = grid.find({gx + dx, gz + dz});
                if (found == grid.end()) continue;
                const uint32_t other = found->second;
                if (scene.cells[other].bounds.max.y > levels[p] + kProbeContent) content = true;
                if (n < neighbors.size() && _cellProbe[other] >= 0) neighbors[n++] = _cellProbe[other];
            }
        }
        _probeNeighbors.push_back(neighbors);
        if (!content) continue;
        const simd_float4 center = _waterProbes[p].center;
        candidates.emplace_back(simd_distance(simd_make_float3(center.x, center.y, center.z), _position), p);
    }
    std::sort(candidates.begin(), candidates.end());
    if (candidates.size() > kMaxProbeCubes) candidates.resize(kMaxProbeCubes);
    if (candidates.empty()) return;
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:_sceneColorFormat
                                                                                             size:kProbeSize
                                                                                        mipmapped:NO];
    descriptor.textureType = MTLTextureTypeCubeArray;
    descriptor.arrayLength = candidates.size();
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;
    _probeCubes = [_device newTextureWithDescriptor:descriptor];
    _probeDepth = [self renderTarget:MTLPixelFormatDepth32Float width:kProbeSize height:kProbeSize samples:1 memoryless:true];
    if (!_probeCubes || !_probeDepth) {
        _probeCubes = nil;
        return;
    }
    for (uint32_t layer = 0; layer < candidates.size(); ++layer) {
        _waterProbes[candidates[layer].second].center.w = float(layer);
        _probePending.push_back(candidates[layer].second);
    }
    std::reverse(_probePending.begin(), _probePending.end());
}

- (void)encodeWaterProbes:(id<MTLCommandBuffer>)commands frame:(const FrameUniforms&)main {
    if (!_deepWaterPipeline || !_reflectWorldPipeline || !_reflectObjectPipeline || !_scene) return;
    if (!_waterProbesBuilt) [self buildWaterProbes];
    if (_probePending.empty() || !_probeCubes) return;
    const gp::SceneGeometry& scene = *_scene;
    if (!_probeInstanceBuffers[_frameIndex]) {
        _probeInstanceBuffers[_frameIndex] = [_device newBufferWithLength:kProbeInstanceCapacity * sizeof(InstanceData)
                                                                 options:MTLResourceStorageModeShared];
    }
    id<MTLBuffer> instances = _probeInstanceBuffers[_frameIndex];
    if (!instances) return;
    auto* destination = static_cast<InstanceData*>(instances.contents);
    uint32_t cursor = 0;
    const simd_float3 directions[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    const simd_float3 ups[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    const float n = kProbeNear;
    const float f = std::max(_farClip, kProbeReach);
    const simd_float4x4 projection = simd_matrix(simd_make_float4(1, 0, 0, 0), simd_make_float4(0, 1, 0, 0),
                                                 simd_make_float4(0, 0, n / (n - f), 1), simd_make_float4(0, 0, -f * n / (n - f), 0));
    std::vector<uint32_t> ranges;
    std::vector<ObjectDraw> draws;
    std::vector<uint32_t> counts(_slotAsset.size(), 0);
    std::vector<uint32_t> picked;
    for (uint32_t done = 0; done < kProbesPerFrame && !_probePending.empty(); ++done) {
        const uint32_t p = _probePending.back();
        const WaterProbe& probe = _waterProbes[p];
        const simd_float3 center = probe.center.xyz;
        const NSUInteger layer = NSUInteger(probe.center.w);
        for (int face = 0; face < 6; ++face) {
            const simd_float4x4 matrix = simd_mul(projection, look_to_lh(center, directions[face], ups[face]));
            const Frustum frustum = make_frustum(matrix);
            ranges.clear();
            for (uint32_t c = 0; c < scene.cells.size(); ++c) {
                const gp::WorldCell& cell = scene.cells[c];
                if (distance_to(cell.bounds, center) > kProbeReach || !intersects(frustum, cell.bounds)) continue;
                for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count; ++r) {
                    if (_materials[_drawRanges[r].material].blend == Blend::Opaque) ranges.push_back(r);
                }
            }
            picked.clear();
            std::fill(counts.begin(), counts.end(), 0);
            for (uint32_t i = 0; i < scene.instances.size(); ++i) {
                const gp::MeshInstance& instance = scene.instances[i];
                const gp::Aabb& box = instance.bounds;
                if (i < _instanceHidden.size() && _instanceHidden[i]) continue;
                if (std::max(box.max.y - box.min.y, std::max(box.max.x - box.min.x, box.max.z - box.min.z)) < kReflectObject) continue;
                if (distance_to(box, center) > kProbeReach || !intersects(frustum, box)) continue;
                const uint32_t key = _assetSlot[instance.asset];
                if (key >= counts.size()) continue;
                ++counts[key];
                picked.push_back(i);
            }
            if (cursor + picked.size() > kProbeInstanceCapacity) return;
            draws.clear();
            std::vector<uint32_t> start(counts.size());
            uint32_t offset = cursor;
            for (uint32_t key = 0; key < counts.size(); ++key) {
                start[key] = offset;
                if (counts[key] > 0) draws.push_back(ObjectDraw{_slotAsset[key], offset, counts[key], _slotLevel[key]});
                offset += counts[key];
            }
            for (uint32_t i : picked) {
                InstanceData& data = destination[start[_assetSlot[scene.instances[i].asset]]++];
                data = _instanceData[i];
                data.fade.x = 1.0f;
                data.fade.z = 0.0f;
            }
            cursor = offset;

            FrameUniforms frame = main;
            frame.view_projection = matrix;
            frame.camera_position = simd_make_float4(center, 1.0f);
            frame.camera_forward = simd_make_float4(directions[face], 0.0f);
            frame.camera_up = simd_make_float4(ups[face], 0.0f);
            frame.shadow = simd_make_float4(0, 0, 0, 0);
            frame.restore = simd_make_float4(0, 0, 0, 0);
            frame.mist = simd_make_float4(0, 0, 0, 0);
            frame.water_plane = simd_make_float4(0, 0, 0, 0);
            frame.enhanced.y = 0;
            frame.texturing = simd_make_float4(0, 0, 0, main.texturing.w);
            frame.weather = simd_make_float4(0, 0, main.weather.z, 0);
            MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = _probeCubes;
            pass.colorAttachments[0].slice = layer * 6 + NSUInteger(face);
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            pass.depthAttachment.texture = _probeDepth;
            pass.depthAttachment.loadAction = MTLLoadActionClear;
            pass.depthAttachment.clearDepth = 0.0;
            pass.depthAttachment.storeAction = MTLStoreActionDontCare;
            id<MTLRenderCommandEncoder> encoder = [self encoder:commands pass:pass name:"water probes"];
            [self bindReflectionEncoder:encoder frame:frame];
            tPass.reflection = true;
            [self drawWorldRanges:ranges encoder:encoder];
            [encoder setCullMode:MTLCullModeNone];
            [self drawObjects:draws pass:ObjectPass::Opaque encoder:encoder instanceBuffer:instances];
            tPass.reflection = false;
            [encoder endEncoding];
        }
        _probePending.pop_back();
    }
}

- (WaterProbeSet)probesForRange:(uint32_t)range {
    WaterProbeSet set{};
    for (WaterProbe& probe : set.probe) {
        probe.rect = simd_make_float4(0, 0, 0, 0);
        probe.center = simd_make_float4(0, 0, 0, -1);
    }
    if (range >= _rangeCell.size() || _rangeCell[range] < 0 || size_t(_rangeCell[range]) >= _cellProbe.size()) return set;
    const int32_t own = _cellProbe[size_t(_rangeCell[range])];
    if (own < 0) return set;
    set.probe[0] = _waterProbes[size_t(own)];
    for (size_t k = 0; k < 8; ++k) {
        const int32_t other = _probeNeighbors[size_t(own)][k];
        if (other >= 0) set.probe[k + 1] = _waterProbes[size_t(other)];
    }
    return set;
}

- (void)drawDeepWater:(id<MTLRenderCommandEncoder>)encoder cull:(MTLCullMode)cull {
    id<MTLTexture> waves = _waterNormalSlot < _textures.size() ? _textures[_waterNormalSlot] : nil;
    id<MTLTexture> ripple = _waterRippleSlot < _textures.size() ? _textures[_waterRippleSlot] : nil;
    id<MTLTexture> detail = _waterDetailSlot < _textures.size() ? _textures[_waterDetailSlot] : nil;
    [encoder setVertexBuffer:_worldVertices offset:0 atIndex:0];
    [encoder setFragmentTexture:waves ?: _black atIndex:4];
    [encoder setFragmentTexture:_black atIndex:5];
    [encoder setFragmentTexture:detail ?: _black atIndex:6];
    [encoder setFragmentTexture:ripple ?: _black atIndex:15];
    [encoder setFragmentTexture:_waterScene atIndex:16];
    [encoder setFragmentTexture:_waterDepth atIndex:17];
    [encoder setFragmentTexture:_probeCubes ?: _blackCube atIndex:21];
    [encoder setFragmentTexture:_waveTextures[_waveCurrent] ?: _black atIndex:22];
    [encoder setDepthStencilState:_depthWrite];
    [encoder setCullMode:cull];
    for (int fall = 0; fall < 2; ++fall) {
        bool bound = false;
        for (uint32_t index : _visibleWorldRanges[1]) {
            const gp::DrawRange& range = _drawRanges[index];
            const MaterialState& material = _materials[range.material];
            if (!material.water || material.waterfall != (fall == 1)) continue;
            if (!bound) {
                [encoder setRenderPipelineState:fall ? _deepFallPipeline : _deepWaterPipeline];
                bound = true;
            }
            [self bindMaterial:range.material encoder:encoder still:!fall];
            if (!fall) {
                const WaterProbeSet probes = [self probesForRange:index];
                [encoder setFragmentBytes:&probes length:sizeof(probes) atIndex:3];
            }
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:range.index_count
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:_worldIndices
                         indexBufferOffset:range.first_index * sizeof(uint32_t)];
            ++_drawCalls;
            _drawnTriangles += range.index_count / 3;
        }
    }
}

- (void)updateMorphs:(float)milliseconds {
    const gp::SceneGeometry& scene = *_scene;
    auto* destination = static_cast<gp::GeometryVertex*>(_morphVertices[_frameIndex].contents);
    for (size_t m = 0; m < scene.morph_assets.size(); ++m) {
        const gp::MorphAsset& morph = scene.morph_assets[m];
        const gp::GeometryVertex* source = scene.asset_vertices.data() + scene.assets[morph.asset].base_vertex;
        gp::GeometryVertex* target = destination + _morphOffsets[m];
        if (m >= _morphRunning.size() || !_morphRunning[m]) {
            std::copy(source, source + morph.wedge_positions.size(), target);
            continue;
        }
        _morphPlayers[m].advance(milliseconds);
        _morphPlayers[m].apply(morph.mesh->positions, _morphScratch);
        for (size_t i = 0; i < morph.wedge_positions.size(); ++i) {
            target[i] = source[i];
            const gp::Vec3& p = _morphScratch[morph.wedge_positions[i]];
            target[i].position[0] = p.x;
            target[i].position[1] = p.y;
            target[i].position[2] = p.z;
        }
    }
}

- (void)drawObjectsWithBlend:(bool)opaque
                     encoder:(id<MTLRenderCommandEncoder>)encoder
              instanceBuffer:(id<MTLBuffer>)instanceBuffer {
    [self drawObjects:_objectDraws pass:opaque ? ObjectPass::Opaque : ObjectPass::Blended encoder:encoder
       instanceBuffer:instanceBuffer];
}

- (void)drawObjects:(const std::vector<ObjectDraw>&)draws
               pass:(ObjectPass)pass
            encoder:(id<MTLRenderCommandEncoder>)encoder
     instanceBuffer:(id<MTLBuffer>)instanceBuffer {
    const gp::SceneGeometry& scene = *_scene;
    [encoder setVertexBuffer:_assetVertices offset:0 atIndex:0];
    [encoder setVertexBuffer:instanceBuffer offset:0 atIndex:3];
    int current = -1;
    bool morphBound = false;
    const bool split = pass == ObjectPass::Opaque && !tPass.shadow && !tPass.reflection && !tPass.prepass;
    for (int phase = 0; phase < (split ? 2 : 1); ++phase) {
    if (split && _prepass) [encoder setDepthStencilState:phase == 1 ? _depthWrite : _depthEqual];
    for (const ObjectDraw& draw : draws) {
        const gp::MeshAsset& asset = scene.assets[draw.asset];
        const int32_t morph = _assetMorph[draw.asset];
        uint32_t baseVertex = asset.base_vertex;
        if (morph >= 0) {
            [encoder setVertexBuffer:_morphVertices[_frameIndex]
                              offset:_morphOffsets[morph] * sizeof(gp::GeometryVertex)
                             atIndex:0];
            morphBound = true;
            baseVertex = 0;
        } else if (morphBound) {
            [encoder setVertexBuffer:_assetVertices offset:0 atIndex:0];
            morphBound = false;
        }
        const bool lod = draw.level > 0 && draw.level <= asset.lod_count;
        const gp::DrawRange* ranges = lod ? &scene.mesh_lod_ranges[scene.mesh_lods[asset.first_lod + draw.level - 1].first_range]
                                          : &scene.asset_ranges[asset.first_range];
        for (uint32_t r = 0; r < asset.range_count; ++r) {
            const gp::DrawRange& range = ranges[r];
            if (range.index_count == 0) continue;
            Blend blend = _materials[range.material].blend;
            if (pass == ObjectPass::Fading) {
                if (blend == Blend::Opaque) blend = Blend::Alpha;
            } else if ((blend == Blend::Opaque) != (pass == ObjectPass::Opaque)) {
                continue;
            }
            if ((tPass.reflection || tPass.shadow || tPass.prepass) && blend != Blend::Opaque) continue;
            if (tPass.prepass && [self cutoutMaterial:range.material]) continue;
            int state = static_cast<int>(blend);
            if (tPass.shadow && ![self cutoutMaterial:range.material]) state = kSolidState;
            if (split) {
                const bool cutout = [self cutoutMaterial:range.material];
                if (cutout != (phase == 1)) continue;
                if (!cutout) state = kSolidState;
            }
            if (state != current) {
                current = state;
                [encoder setRenderPipelineState:tPass.prepass    ? _prepassObjectPipeline
                                         : tPass.cube       ? _cubeObjectPipeline
                                         : tPass.shadow     ? (state == kSolidState && _shadowSolidObjectPipeline ? _shadowSolidObjectPipeline : _shadowObjectPipeline)
                                         : tPass.reflection ? _reflectObjectPipeline
                                         : (state == kSolidState ? _objectSolidPipeline : _objectPipelines[state])];
            }
            [self bindMaterial:range.material encoder:encoder];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:range.index_count
                                 indexType:lod ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32
                               indexBuffer:lod ? _meshLodIndices : _assetIndices
                         indexBufferOffset:lod ? range.first_index * sizeof(uint16_t) : range.first_index * sizeof(uint32_t)
                             instanceCount:draw.instance_count * tPass.faces
                                baseVertex:baseVertex
                              baseInstance:draw.first_instance];
            ++_drawCalls;
            _drawnTriangles += range.index_count / 3 * draw.instance_count;
        }
    }
    }
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
}

- (void)drawInMTKView:(MTKView*)view {
    const bool still = _stillFrame;
    _stillFrame = false;
    const BOOL held = _worldHeld;
    if (still) _worldHeld = YES;
    [self drawFrame:view still:still];
    _worldHeld = held;
}

- (void)advanceWorld:(float)dt realDt:(float)realDt now:(CFTimeInterval)now {
    [self updateHeroWeapon];
    if (_interaction && _actors && _heroActor < _actors->actors.size()) {
        _interaction->set_user_position(_actors->actors[_heroActor].transform.position);
        const simd_float3 look = [self forward];
        _interaction->set_user_facing(gp::Vec3{look.x, 0, look.z});
    }
    if (_interaction && !_worldHeld) {
        _interaction->update(dt);
        for (const gp::ItemHit& hit : _interaction->take_item_hits()) {
            const gp::Vec3& at = hit.position;
            const gp::MaterialGroup ground =
                _collision ? _collision->material_at(gp::Vec3{at.x, at.y + 30.0f, at.z}, 200.0f) : gp::MaterialGroup::Undefined;
            [GameAudio.shared playHitAt:simd_make_float3(at.x, at.y, at.z)
                               velocity:simd_make_float3(hit.velocity.x, hit.velocity.y, hit.velocity.z)
                                 medium:gp::SoundMedium::Item
                               material:hit.material
                            otherMedium:gp::SoundMedium::Level
                          otherMaterial:gp::sound_material(ground)
                                contact:gp::HitContact::Level
                          otherVelocity:simd_make_float3(0, 0, 0)];
        }
        const std::vector<uint32_t>& taken = _interaction->taken_vobs();
        while (_takenCursor < taken.size()) [self hideVob:taken[_takenCursor++]];
    }
    if (_hero && self.breathHandler) {
        const gp::HeroStatus& status = _hero->status();
        const float maximum = status.breath_max;
        const float left = maximum > 0 ? status.breath : 0.0f;
        const bool diving = status.state == gp::HeroState::Dive && maximum > 0;
        if (std::fabs(left - _heroBreath) > 0.05f || diving != _heroBreathShown) {
            _heroBreath = left;
            _heroBreathShown = diving;
            self.breathHandler(left, maximum, diving ? YES : NO);
        }
    }
    if (_hero && self.waterHandler) {
        const gp::HeroState state = _hero->status().state;
        const NSInteger role = state == gp::HeroState::Swim ? 1 : state == gp::HeroState::Dive ? 2 : 0;
        if (role != _heroWaterRole) {
            _heroWaterRole = role;
            self.waterHandler(role);
        }
    }
    if (_interaction && _hero && _interaction->busy() && _actors && _heroActor < _actors->actors.size()) {
        _hero->adopt_heading(_actors->actors[_heroActor]);
    }
    if (_interaction && _hero && !_worldHeld && _interaction->on_ladder()) {
        const float climb = -_moveInput.y;
        _interaction->climb(climb > kLadderStick ? 1 : climb < -kLadderStick ? -1 : 0);
    }
    [self updateLockSwitch:dt];
    if (_hero && _heroWorld && !_worldHeld && _heroActor < _actors->actors.size() &&
        !(_interaction && _interaction->busy())) {
        if (self.heroFlying) {
            [self flyHero:dt];
        } else {
            if (_heroEndTransform) {
                _heroEndTransform = NO;
                if (_simulation) _simulation->end_transform();
            }
            if (_simulation) {
                const bool magic = _hero->weapon() == gp::WeaponMode::Magic;
                const uint32_t focus = _focus.kind == gp::FocusKind::Npc && _focus.index < _actors->actors.size() &&
                                               _focus.index != _heroActor
                                           ? uint32_t(_focus.index)
                                           : UINT32_MAX;
                const uint32_t focusItem = _focus.kind == gp::FocusKind::Item ? uint32_t(_focus.index) : gp::NpcSimulation::kNoItem;
                const uint32_t focusMob = _focus.kind == gp::FocusKind::Mob ? uint32_t(_focus.index) : gp::NpcSimulation::kNoItem;
                _simulation->set_hero_cast(magic && (_heroAttack || CACurrentMediaTime() < _tapUntil[0]), focus, focusItem,
                                           _moveInput.x, focusMob);
            }
            [self advanceItemUse];
            _hero->set_events_pending(_simulation && (_simulation->hero_queue_size() > 0 || _simulation->hero_in_state()));
            gp::Vec3 carried;
            if (_interaction && _interaction->take_exit_velocity(carried)) _hero->carry(carried);
            _hero->update(_actors->actors[_heroActor], [self heroInput], *_heroWorld, dt);
            [self spawnLandingDust];
            if (_simulation) {
                const uint32_t aimed = _focus.kind == gp::FocusKind::Npc && _focus.index < _actors->actors.size() &&
                                               _focus.index != _heroActor
                                           ? uint32_t(_focus.index)
                                           : UINT32_MAX;
                if (_hero->status().shot) _simulation->shoot_arrow(uint32_t(_heroActor), aimed);
                if (_hero->aiming()) _simulation->aim_threat(uint32_t(_heroActor), aimed);
            }
            [self finishApproach];
        }
    }
    [self updateTargetLock];
    [self updateFocus];
    [self updateHighlight:dt];
    [self updateHeroLook];
    [self restoreCutsceneCamera];
    [self updateCamera:dt];
    [GameAudio.shared setCameraLocationHint:self.cameraLocationHint];
    [GameAudio.shared setRainWeight:self.rainWeight
                               snow:self.weatherType == 0
                             damped:_underwater || self.cameraLocationHint != 0];
    [GameAudio.shared updateWithListener:_position forward:[self forward] up:simd_make_float3(0, 1, 0) delta:realDt];
    NSInteger weather = 1;
    if ([GameAudio.shared takeWeatherType:&weather]) self.weatherType = weather;
    _time = float(now - _startTime);
    if (_simulation) {
        _simulation->set_focus(gp::Vec3{_position.x, _position.y, _position.z});
        if (!_worldHeld) _simulation->update(dt, _timeScale);
        if (_triggers && !_worldHeld) [self updateTriggers:dt];
        [self applyCutsceneCamera];
        if (!_worldHeld) [GameAudio.shared setMusicSituation:static_cast<gp::MusicSituation>(_simulation->hero_threat())];
        for (const gp::AttackSound& sound : _simulation->take_attack_sounds()) {
            [GameAudio.shared playAttackAt:simd_make_float3(sound.position.x, sound.position.y, sound.position.z)
                                  attacker:static_cast<gp::SoundMedium>(sound.attacker_medium)
                          attackerMaterial:sound.attacker_material
                                    target:static_cast<gp::SoundMedium>(sound.target_medium)
                            targetMaterial:sound.target_material];
        }
        const std::vector<gp::Vec3> dust = _simulation->take_arrow_dust();
        if (!dust.empty() && _effects && _simulator) {
            const auto found = _effects->definition_names.find("PFX_DUST");
            if (found != _effects->definition_names.end() && found->second < _effects->definitions.size()) {
                gp::ParticleDef def = _effects->definitions[found->second];
                def.size_start = gp::Vec2{def.size_start.x * kArrowDustSize, def.size_start.y * kArrowDustSize};
                for (const gp::Vec3& at : dust) {
                    gp::Transform transform;
                    transform.position = at;
                    _simulator->release_when_dead(_simulator->spawn(def, transform));
                }
            }
        }
        const gp::NpcSimulation::HeroRumble rumble = _simulation->take_hero_rumble();
        for (int k = 0; k < rumble.casts; ++k) [GameHaptics.shared heroCast];
        for (int k = 0; k < rumble.shots; ++k) [GameHaptics.shared heroShot];
        if (_heroMode) {
            const gp::Fighter& heroFighter = _simulation->hero_fighter();
            [GameHaptics.shared heroHitpoints:heroFighter.attribute[gp::AttrHitpoints]
                                      maximum:heroFighter.attribute[gp::AttrHitpointsMax]];
        }
        [GameHaptics.shared update];
        for (const gp::NpcSimulation::Spark& spark : _simulation->take_sparks()) {
            if (!_effects || !_simulator) continue;
            const auto found = _effects->definition_names.find(spark.name);
            if (found == _effects->definition_names.end() || found->second >= _effects->definitions.size()) continue;
            gp::Transform transform;
            transform.position = spark.position;
            _simulator->release_when_dead(_simulator->spawn(_effects->definitions[found->second], transform));
        }
        for (const gp::NpcSimulation::HitSound& sound : _simulation->take_hit_sounds()) {
            [GameAudio.shared playHitAt:simd_make_float3(sound.position.x, sound.position.y, sound.position.z)
                               velocity:simd_make_float3(sound.velocity.x, sound.velocity.y, sound.velocity.z)
                                 medium:static_cast<gp::SoundMedium>(sound.medium)
                               material:sound.material
                            otherMedium:static_cast<gp::SoundMedium>(sound.other_medium)
                          otherMaterial:sound.other_material
                                contact:sound.level ? gp::HitContact::Level : gp::HitContact::Object
                          otherVelocity:simd_make_float3(0, 0, 0)];
        }
        for (const gp::NpcSimulation::ScriptSound& sound : _simulation->take_script_sounds()) {
            [GameAudio.shared playSound:[NSString stringWithUTF8String:sound.name.c_str()]
                                     at:simd_make_float3(sound.position.x, sound.position.y, sound.position.z)];
        }
        _clockMinutes = _simulation->minutes_of_day();
    } else if (!_worldHeld) {
        _clockMinutes = std::fmod(_clockMinutes + dt * _timeScale / 60.0f, 1440.0f);
    }
    if (!_worldHeld) [self updateVisualFx:dt];
}

- (void)drawFrame:(MTKView*)view still:(bool)still {
    const CFTimeInterval now = still && _lastFrame > 0 ? _lastFrame : CACurrentMediaTime();
    ++_frameNumber;
    const float realDt = !still && _lastFrame > 0 ? std::min(float(now - _lastFrame), 0.1f) : 0.0f;
    const float dt = realDt * (_triggers ? _triggers->motion_factor() : 1.0f);
    _lastDelta = std::max(dt, 0.001f);
    _lastFrame = now;
    if ((_upscale || _capturePath) && view.framebufferOnly) view.framebufferOnly = NO;
    if (!still) [self advanceWorld:dt realDt:realDt now:now];
    const double simulationMs = (CACurrentMediaTime() - now) * 1000.0;

    const CFTimeInterval drawableStart = CACurrentMediaTime();
    id<CAMetalDrawable> drawable = view.currentDrawable;
    const CFTimeInterval drawableEnd = CACurrentMediaTime();
    const CGSize outputSize = view.drawableSize;
    const CGSize renderSize = _upscale ? CGSizeMake(std::max(1.0, std::round(outputSize.width * _graphics.render_scale)),
                                                    std::max(1.0, std::round(outputSize.height * _graphics.render_scale)))
                                       : outputSize;
    MTLRenderPassDescriptor* pass =
        _hdr ? [self hdrPassWithSize:renderSize clearColor:view.clearColor] : view.currentRenderPassDescriptor;
    if (!pass || !drawable) {
        return;
    }
    _pictureRedirect = false;
    if (!_hdr && _pictureOn && _picturePipeline) pass = [self picturePass:pass drawable:drawable size:outputSize];

    const CFTimeInterval semaphoreStart = CACurrentMediaTime();
    dispatch_semaphore_wait(_frameSemaphore, DISPATCH_TIME_FOREVER);
    const CFTimeInterval semaphoreEnd = CACurrentMediaTime();
    _frameIndex = (_frameIndex + 1) % kFramesInFlight;
    [_profiler beginFrame:_frameIndex];
    [_profiler cpuPart:"simulation" milliseconds:simulationMs];
    CpuLap lap{_profiler, semaphoreEnd};
    id<MTLBuffer> instanceBuffer = _instanceBuffers[_frameIndex];

    [self syncActorResources];
    id<MTLCommandBuffer> commands = [_queue commandBuffer];
    [self encodeWaves:commands dt:dt];
    [self attachSceneDistance:pass];
    [self attachGBuffer:pass];
    id<MTLRenderCommandEncoder> encoder = nil;
    id<MTLParallelRenderCommandEncoder> parallel = nil;
    _drawCalls = 0;
    _drawnTriangles = 0;

    const CGSize size = renderSize;
    if (_scene && size.width > 0 && size.height > 0) {
        FrameUniforms frame{};
        const float rainWeight = _rainSchedule.update(gp::sky_time(_clockMinutes));
        const uint32_t day = _rainSchedule.day();
        const gp::SkyState skyState =
            gp::sky_state(_sky, _clockMinutes, _oldWorld, gp::sky_day_variant(_clockMinutes, day, _skyFrameCounts),
                          _graphics.smooth_sky);
        _aspect = float(size.width / size.height);
        if (_effects) {
            const gp::MobScene* mobs = _simulation ? _simulation->mob_scene() : nullptr;
            _groupStates = _effects->group_states(_clockMinutes, [mobs](int32_t vob) {
                return mobs ? mobs->fire_state(size_t(vob)) : -1;
            });
        }
        _rainWeight = _rainOverride >= 0 ? _rainOverride : (_rainEnabled ? rainWeight : 0.0f);
        if (_simulation) _simulation->set_rain_weight(_rainWeight);
        [self updateWeather:dt now:now - _startTime];
        const float altitude = gp::fog_altitude(_position.y, _worldMinY, _worldMaxY);
        const gp::FogState background = gp::fog_state(skyState, gp::kSkyFarZ, _rainWeight, altitude, _gothic1);
        const gp::Vec3 backgroundColor{background.color.x * 255.0f, background.color.y * 255.0f,
                                       background.color.z * 255.0f};
        _zoneState = gp::evaluate_zones(_zones, gp::Vec3{_position.x, _position.y, _position.z}, backgroundColor);
        gp::FogState fog = gp::fog_state(skyState, _zoneState.fog_range * _sightScale, _rainWeight, altitude, _gothic1,
                                         _zoneState.override_color ? &_zoneState.color : nullptr);
        const double nowMs = (now - _startTime) * 1000.0;
        bool below = false;
        float surface = 0;
        if (_graphics.water && _collision && !_rangeWater.empty()) {
            float best = std::numeric_limits<float>::max();
            for (size_t r = 0; r < _rangeWater.size(); ++r) {
                const simd_float4 w = _rangeWater[r];
                if (w.w < 0.5f || !_materials[_scene->world_ranges[r].material].water) continue;
                const simd_float4 box = _rangeWaterBox[r];
                if (_position.x < box.x || _position.x > box.z || _position.z < box.y || _position.z > box.w) continue;
                if (_position.y > w.y - 5.0f || w.y - _position.y >= best) continue;
                best = w.y - _position.y;
                surface = w.y;
            }
            if (best < std::numeric_limits<float>::max()) {
                below = !_collision->occluded(gp::Vec3{_position.x, _position.y, _position.z},
                                              gp::Vec3{_position.x, surface - 5.0f, _position.z});
            }
        }
        const bool wasUnderwater = _underwater;
        _underwater = _forcedUnderwater || below;
        if (_underwater && !wasUnderwater) _underwaterStartMs = -1;
        _underwaterSurface = below ? surface : _position.y + 200.0f;
        if (_underwater) {
            if (_underwaterStartMs < 0) _underwaterStartMs = nowMs;
            const gp::UnderwaterFog water = gp::underwater_fog(_gothic1);
            fog.start = 0;
            fog.end = water.end;
            fog.color = gp::Vec3{water.color.x / 255.0f, water.color.y / 255.0f, water.color.z / 255.0f};
        }
        _skyFrame = skyState;
        const float density = gp::fog_density(skyState, altitude);
        _skyFrame.sun_alpha = gp::planet_alpha(skyState.sun_alpha, skyState.sun_direction.y, density, _rainWeight, _gothic1);
        _skyFrame.moon_alpha =
            gp::planet_alpha(skyState.moon_alpha, skyState.moon_direction.y, density, _rainWeight, _gothic1);
        _domeFrame = gp::sky_dome_frame(_skyFrame, _clockMinutes, fog.color, day, _skyFrameCounts, _graphics.smooth_sky);
        _barrierVisible = false;
        if (!_barrierMesh.positions.empty()) {
            const double timeMs = (now - _startTime) * 1000.0;
            _barrierVisible = _barrierCycle.update(dt * 1000.0f, timeMs);
            if (_barrierVisible) {
                auto* out = static_cast<gp::BarrierVertex*>(_barrierBuffers[_frameIndex].contents);
                for (int layer = 0; layer < 2; ++layer) {
                    gp::barrier_layer_vertices(_barrierMesh, layer, timeMs, _barrierScratch);
                    std::copy(_barrierScratch.begin(), _barrierScratch.end(), out + layer * _barrierScratch.size());
                }
                _barrierThunder.update(_barrierMesh, dt * 1000.0f, timeMs, _barrierCycle.holding());
                for (int bolt = _barrierThunder.take_spawned(); bolt > 0; --bolt) [GameHaptics.shared barrierThunder];
                [self buildBolts];
            }
        }
        if (_shootingStars) {
            const simd_float3 at = [self forward];
            _shootingStarVisible =
                _shootingStars->update(dt, gp::sky_time(_clockMinutes), _rainWeight, gp::Vec3{at.x, at.y, at.z},
                                       gp::Vec3{std::cos(_yaw), 0, -std::sin(_yaw)});
        }
        if (!_domeReady || [self tonedSky]) {
            _planeFrame = gp::sky_plane_frame(_skyFrame, _clockMinutes, day, _skyFrameCounts, (now - _startTime) * 1000.0,
                                              _rainWeight, fog, density, _graphics.smooth_sky);
            if (_underwater) {
                _planeFrame.fog_start = 0;
                _planeFrame.fog_end = gp::underwater_fog(true).sky_end;
            }
        }
        const float milliseconds = dt * 1000.0f;
        for (int layer = 0; layer < 2; ++layer) {
            const gp::Vec2& scroll = _domeFrame.layers[layer].scroll_per_ms;
            _domeOffsets[layer] = simd_make_float2(std::fmod(_domeOffsets[layer].x + scroll.x * milliseconds, 1.0f),
                                                   std::fmod(_domeOffsets[layer].y + scroll.y * milliseconds, 1.0f));
        }
        _domeOffsets[2] = simd_make_float2(std::fmod(_domeOffsets[2].x + 1.3e-5f * milliseconds, 1.0f),
                                           std::fmod(_domeOffsets[2].y + 3.0e-6f * milliseconds, 1.0f));
        _farClip = fog.end + gp::kCameraFarClipMargin;
        _vobFar = _zoneState.vob_far * _vobFarScale;
        _fovY = fov_y(_aspect);
        if (_cutsceneOn && _cutsceneFov != 1.0f) {
            const float wide = 2.0f * std::atan(std::tan(_fovY * 0.5f) * _aspect) * _cutsceneFov;
            _fovY = 2.0f * std::atan(std::tan(std::clamp(wide, 0.1f, 3.0f) * 0.5f) / std::max(_aspect, 0.25f));
        }
        _viewAspect = _aspect;
        if (_underwater && !_graphics.water) {
            const float base = _fovY;
            const float fovX = 2.0f * std::atan(std::tan(base * 0.5f) * _aspect);
            const gp::Vec2 wobble = gp::underwater_fov(gp::Vec2{fovX * 180.0f / float(M_PI), base * 180.0f / float(M_PI)},
                                                       float(nowMs - _underwaterStartMs));
            const float x = std::clamp(wobble.x, 10.0f, 170.0f) * float(M_PI) / 180.0f;
            _fovY = std::clamp(wobble.y, 10.0f, 170.0f) * float(M_PI) / 180.0f;
            _viewAspect = std::tan(x * 0.5f) / std::tan(_fovY * 0.5f);
        }
        const simd_float4x4 projection = perspective_reverse_z(_fovY, _viewAspect, kNear, std::max(_farClip, kNear * 2));
        _projectionParams = simd_make_float4(projection.columns[2].z, projection.columns[3].z, projection.columns[0].x,
                                             projection.columns[1].y);
        [self stepTremor:dt];
        const simd_float4x4 cameraMatrix = look_to_lh(_position + _tremorOffset, [self forward],
                                                      _cutsceneOn ? _cutsceneUp : simd_make_float3(0, 1, 0));
        simd_float4x4 jittered = projection;
        if (_temporal) {
            _jitterIndex = _jitterIndex % 32 + 1;
            _jitter = simd_make_float2(halton(_jitterIndex, 2) - 0.5f, halton(_jitterIndex, 3) - 0.5f);
            jittered.columns[2].x += _jitter.x * 2.0f / float(size.width);
            jittered.columns[2].y -= _jitter.y * 2.0f / float(size.height);
            if (simd_distance(_position, _lastPosition) > 1000.0f) _historyReset = true;
            _lastPosition = _position;
        }
        _viewProjection = simd_mul(projection, cameraMatrix);
        [self updateFocusAnchor];
        frame.view_projection = simd_mul(jittered, cameraMatrix);
        _jitteredViewProjection = frame.view_projection;
        frame.camera_position = simd_make_float4(_position, 1);
        const simd_float3 forward = simd_normalize([self forward]);
        const simd_float3 right = simd_normalize(simd_cross(simd_make_float3(0, 1, 0), forward));
        frame.camera_right = simd_make_float4(right, 0);
        frame.camera_up = simd_make_float4(simd_cross(forward, right), 0);
        frame.camera_forward = simd_make_float4(forward, 0);
        frame.fog_color = simd_make_float4(to_simd(fog.color), 1);
        frame.daylight = simd_make_float4(to_simd(skyState.light), 1);
        if (_wind) {
            _wind->update(dt);
            frame.wind = simd_make_float4(to_simd(_wind->vector()), std::min(std::min(_farClip, _vobFar), kWindReach));
            if (_groundMap && !_underwater) {
                const float ground = _ground.at(_position.x, _position.z);
                const float above = ground > kMistNoGround && ground < gp::kNoGround ? std::max(_position.y - ground, 0.0f) : 1.0e5f;
                frame.mist = simd_make_float4(kMistDensity * mist_level(_clockMinutes, _rainWeight), kMistHeight, kMistReach, above);
                frame.mist_map = simd_make_float4(_ground.origin_x, _ground.origin_z, 1.0f / (_ground.cell * float(_ground.width)),
                                                  1.0f / (_ground.cell * float(_ground.height)));
            }
            if (_roofMap && !_underwater) {
                frame.weather = simd_make_float4(_wet.ground, _wet.puddles, _flash, std::clamp(_rainWeight, 0.0f, 1.0f));
                frame.roof_map = simd_make_float4(_roof.origin_x, _roof.origin_z, 1.0f / (_roof.cell * float(_roof.width)),
                                                  1.0f / (_roof.cell * float(_roof.height)));
            } else if (!_underwater) {
                frame.weather = simd_make_float4(0, 0, _flash, 0);
            }
            if (_graphics.wind_sway) {
                const float target = _wind->enabled() ? _wind->strength() : 0.0f;
                _swayStrength += (target - _swayStrength) * std::clamp(dt / kSwaySettle, 0.0f, 1.0f);
                const simd_float2 heading = simd_make_float2(std::sin(_wind->heading()), std::cos(_wind->heading()));
                if (simd_length(_swayHeading) < 0.5f) _swayHeading = heading;
                _swayHeading = simd_normalize(_swayHeading + (heading - _swayHeading) * std::clamp(dt / kSwayTurn, 0.0f, 1.0f) + 1e-6f);
                frame.sway = simd_make_float4(1.0f, _swayStrength, kSwayFlutter, std::atan2(_swayHeading.x, _swayHeading.y));
            }
        }
        frame.fog_range = simd_make_float4(fog.start, fog.end, _time, 0);
        frame.enhanced = simd_make_float4(_graphics.smooth_lighting ? 1.0f : 0.0f, _sampleCount > 1 ? 1.0f : 0.0f,
                                           _hdr && !(_effectOff & (1u << kEffectHdr)) ? gp::kEmissiveBoost : 0.0f, 0);
        frame.light_scale = simd_make_float4(gp::kVertexLightScale, gp::kLightmapScale, 0, 0);
        {
            const float rain = std::clamp(_rainWeight, 0.0f, 1.0f);
            const float smoothed = (_waterRain + rain) * 0.5f;
            _waterRain = rain;
            _waterTravel = std::fmod(_waterTravel + dt * kWaterSpeed * (1.0f + smoothed), kWaterTravelPeriod);
            frame.water_deep = simd_make_float4(std::max(1000.0f, _farClip - 1000.0f), smoothed, _waterTravel, 0);
            const bool sunUp = _skyFrame.sun_light.y > -0.08f;
            const gp::Vec3 toLight = sunUp ? _skyFrame.sun_light : _skyFrame.moon_light;
            frame.water_light = simd_make_float4(simd_normalize(to_simd(toLight) + simd_make_float3(0, 1e-6f, 0)), sunUp ? 1.0f : 0.0f);
            const float wet = std::clamp(0.833f * smoothed, 0.0f, 1.0f);
            const float scale = (1.0f - wet) * (sunUp ? 1.0f : 0.6f) + 0.4f * wet;
            frame.water_sun = simd_make_float4(to_simd(skyState.light) * scale, 0);
            frame.projection = simd_make_float4(_projectionParams.x, _projectionParams.y, float(size.width), float(size.height));
        }
        frame.texturing = simd_make_float4(_graphics.detail_texture && _grainSlot < _textures.size() && _textures[_grainSlot] ? 1.0f : 0.0f,
                                           _graphics.triplanar ? 1.0f : 0.0f, _graphics.normal_maps && !(_effectOff & (1u << kEffectRelief)) ? 1.0f : 0.0f,
                                           _temporal ? std::max(std::log2(float(size.width) / float(outputSize.width)) - 1.0f, kUpscaleMipBias) : 0.0f);
        _sunModel = _graphics.sun_model && _scene->baked_sun.valid;
        if (_sunModel) {
            const gp::BakedSun& baked = _scene->baked_sun;
            const float clear = 1.0f - std::clamp(_rainWeight, 0.0f, 1.0f);
            const float up = std::clamp(_skyFrame.sun_light.y * 5.0f, 0.0f, 1.0f);
            const float fraction = std::clamp(_skyFrame.sun_alpha, 0.0f, 1.0f) * up * clear;
            const simd_float3 daylight = to_simd(skyState.light);
            const float ambient = (0.299f * baked.ambient.x + 0.587f * baked.ambient.y + 0.114f * baked.ambient.z) / 255.0f;
            const float sun = (0.299f * baked.sun.x + 0.587f * baked.sun.y + 0.114f * baked.sun.z) / 255.0f;
            _sunFraction = fraction;
            frame.sun_light = simd_make_float4(daylight * kSunTint * (sun * gp::kVertexLightScale * kSunBoost * fraction), fraction);
            frame.sky_light = simd_make_float4(daylight * (1.0f - (1.0f - kAmbientDim) * fraction), ambient);
            frame.baked_sun = simd_make_float4(to_simd(baked.direction), sun);
            const simd_float3 aim = simd_normalize(simd_mix(to_simd(baked.direction), simd_normalize(to_simd(_skyFrame.sun_light)),
                                                            simd_make_float3(kSunAim, kSunAim, kSunAim)));
            frame.sun_aim = simd_make_float4(aim, 0);
        }
        _glow = _graphics.atmosphere ? gp::atmosphere_glow(_skyFrame, _rainWeight) : gp::AtmosphereGlow{};
        frame.underwater = simd_make_float4(_underwater && _graphics.water ? 1.0f : 0.0f, _underwaterSurface,
                                            std::clamp(simd_length(to_simd(_glow.sun)) * 4.0f, 0.0f, 1.0f), 0);
        const float leaves = _graphics.foliage_translucency
                                 ? gp::kLeafTranslucency * std::clamp(_skyFrame.sun_light.y * 5.0f, 0.0f, 1.0f) *
                                       std::clamp(_skyFrame.sun_alpha, 0.0f, 1.0f) * (1.0f - std::clamp(_rainWeight, 0.0f, 1.0f))
                                 : 0.0f;
        frame.sun_direction = simd_make_float4(to_simd(_skyFrame.sun_light), leaves);
        frame.sky_params = simd_make_float4(0, 0, 0, 0);
        frame.sky_low = simd_make_float4(0, 0, 0, 0);
        frame.sky_high = simd_make_float4(0, 0, 0, 0);
        if ([self skyOn]) {
            const simd_float3 sun = simd_normalize(to_simd(_skyFrame.sun_direction));
            const float rain = gp::rain_cloud_alpha(_rainWeight);
            const float clear = 1.0f - std::clamp(_rainWeight, 0.0f, 1.0f);
            const float night = smooth_step(0.05f, 0.25f, -sun.y);
            const simd_float3 base = to_simd(fog.color);
            const float scale = std::clamp(_zoneState.sky_scale, 0.0f, 1.0f);
            auto soft = [](simd_float3 c) {
                for (int i = 0; i < 3; ++i) {
                    if (c[i] > kSkyKnee) c[i] = kSkyKnee + (1.0f - kSkyKnee) * (1.0f - std::exp(-(c[i] - kSkyKnee) / (1.0f - kSkyKnee)));
                }
                return c;
            };
            frame.sky_params = simd_make_float4(std::atan2(sun.z, sun.x), kSkyRainFlatten * rain, 1,
                                                kSkyBandDay + (kSkyBandNight - kSkyBandDay) * night);
            frame.sky_low = simd_make_float4(soft(base + to_simd(_domeFrame.horizon) * (scale * kSkyHaze)), kAirglow * night * clear);
            frame.sky_high = simd_make_float4(soft(base + to_simd(_domeFrame.zenith) * scale), kMilkyWay * night * clear);
        }
        frame.wave_area = simd_make_float4(0, 0, kWaveCell, 0);
        if (_wavePipeline && _waveTextures[0]) {
            const simd_int2 origin = _waveOrigins[_waveCurrent];
            frame.wave_area = simd_make_float4(float(origin.x) * kWaveCell, float(origin.y) * kWaveCell, kWaveCell, float(kWaveSize));
        }
        for (auto& pusher : frame.pushers) pusher = simd_make_float4(0, 0, 0, 0);
        if (_actors && _graphics.wind_sway) {
            simd_float3 center = _position;
            if (_heroActor < _actors->actors.size()) {
                const gp::Vec3& h = _actors->actors[_heroActor].transform.position;
                center = simd_make_float3(h.x, h.y, h.z);
            }
            const size_t total = _actors->actors.size();
            if (_pushPrev.size() != total) {
                _pushPrev.assign(total, simd_make_float3(0, 0, 0));
                _pushMotion.assign(total, -1.0f);
            }
            const float step = std::max(dt, 0.001f);
            std::vector<std::pair<float, simd_float4>> near;
            for (size_t a = 0; a < total; ++a) {
                const gp::Actor& actor = _actors->actors[a];
                const simd_float3 p = simd_make_float3(actor.transform.position.x, actor.transform.position.y, actor.transform.position.z);
                if (_pushMotion[a] < 0) {
                    _pushMotion[a] = 0;
                } else {
                    const float speed = std::min(simd_distance(p, _pushPrev[a]) / step, 2000.0f);
                    const float target = std::clamp(speed / kPlantPushSpeed, 0.0f, 1.0f);
                    _pushMotion[a] += (target - _pushMotion[a]) * std::min(1.0f, step * kPlantPushEase);
                }
                _pushPrev[a] = p;
                if (actor.hidden) continue;
                const float d = simd_distance_squared(p, center);
                if (d <= kPlantPushReach * kPlantPushReach) near.emplace_back(d, simd_make_float4(p, 0.02f + 0.98f * _pushMotion[a]));
            }
            std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            const size_t count = std::min<size_t>(near.size(), std::size(frame.pushers));
            for (size_t i = 0; i < count; ++i) frame.pushers[i] = near[i].second;
        }
        frame.toned_fog0 = simd_make_float4(0, 0, 0, 0);
        frame.toned_fog1 = simd_make_float4(0, 0, 0, 0);
        frame.toned_fog_params = simd_make_float4(0, 0, 0, 0);
        frame.toned_light = simd_make_float4(0, 1, 0, 0);
        {
            const bool tonedSky = [self tonedSky];
            const bool tonedFog = _graphics.toned_fog && !(_effectOff & (1u << kEffectFog));
            if (tonedSky || tonedFog) {
                const float rainToned = std::clamp((_rainWeight - 0.2f) / 0.3f, 0.0f, 1.0f);
                _tonedSkyFrame = gp::toned_sky(_clockMinutes, gp::sky_day_variant(_clockMinutes, day, _skyFrameCounts), rainToned);
                const float h = std::max(gp::fog_altitude(_position.y, _worldMinY, _worldMaxY), _tonedSkyFrame.fog_distance);
                frame.toned_fog0 = simd_make_float4(to_simd(_tonedSkyFrame.fog0), tonedFog ? 1.0f : 0.0f);
                frame.toned_fog1 = simd_make_float4(to_simd(_tonedSkyFrame.fog1), _tonedSkyFrame.density);
                frame.toned_fog_params = simd_make_float4(1.0f - h, rainToned, tonedSky ? 1.0f : 0.0f, 0);
                const bool sunUp = _skyFrame.sun_light.y >= -0.08f;
                frame.toned_light = simd_make_float4(simd_normalize(to_simd(sunUp ? _skyFrame.sun_light : _skyFrame.moon_light)), 0);
                if (tonedSky) {
                    const float night = smooth_step(0.05f, 0.25f, -_skyFrame.sun_direction.y);
                    const float clear = 1.0f - std::clamp(_rainWeight, 0.0f, 1.0f);
                    frame.sky_high.w = kMilkyWay * night * clear;
                }
            }
        }
        frame.sun_glow = simd_make_float4(to_simd(_glow.sun), 0);
        frame.sky_zenith = simd_make_float4(_domeReady ? to_simd(_domeFrame.zenith) : to_simd(fog.color), 0);
        frame.moon_direction = simd_make_float4(simd_normalize(to_simd(_skyFrame.moon_direction)), simd_length(to_simd(_glow.moon)));
        _grade = _graphics.color_grading && !_underwater && !(_effectOff & (1u << kEffectGrading)) ? gp::color_grade(_skyFrame, _rainWeight) : gp::ColorGrade{};
        _shaftSun = simd_make_float4(0, 0, 0, 0);
        _sunGlare = simd_make_float4(0, 0, 0, 0);
        if (_hdr && _graphics.bloom > 0 && !_underwater) {
            const simd_float3 sunDirection = simd_normalize(to_simd(_skyFrame.sun_light));
            const float facing = simd_dot(sunDirection, simd_normalize(forward));
            const simd_float4 clip = simd_mul(frame.view_projection, simd_make_float4(_position + sunDirection * 100000.0f, 1.0f));
            const float weight = smooth_step(0.2f, 0.75f, facing) * std::clamp(_skyFrame.sun_alpha, 0.0f, 1.0f) *
                                 (1.0f - std::clamp(_rainWeight, 0.0f, 1.0f)) * smooth_step(-0.05f, 0.05f, sunDirection.y) *
                                 ([self skyOn] ? 1.0f - (1.0f - kSkyHighSunGlare) * smooth_step(0.1f, 0.5f, sunDirection.y) : 1.0f);
            if (clip.w > 0 && weight > 0.001f) {
                _sunGlare = simd_make_float4(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f, weight, 0);
                _shaftColor = to_simd(_glow.sun) / gp::kSunGlow;
            }
        }
        _godRays = false;
        if (_hdr && _graphics.light_shafts && !(_underwater && _graphics.water)) {
            const simd_float3 sunDirection = simd_normalize(to_simd(_skyFrame.sun_direction));
            const simd_float4 clip = simd_mul(frame.view_projection, simd_make_float4(_position + sunDirection * kGodRayDistance, 1.0f));
            if (_rainWeight <= kGodRayRain && sunDirection.y >= 0 && clip.w > 0) {
                const float u = clip.x / clip.w * 0.5f + 0.5f;
                const float v = 0.5f - clip.y / clip.w * 0.5f;
                const float outside = std::max(std::max(-u, u - 1.0f), std::max(-v, v - 1.0f));
                const float fade = std::clamp(1.0f - std::max(outside, 0.0f) / kGodRayEdge, 0.0f, 1.0f);
                const float rain = std::clamp(_rainWeight * kGodRayRainScale, 0.0f, 1.0f);
                const float strength = (1.0f - rain) * 1.0f + rain * kGodRayRainStrength;
                const float weight = std::clamp(2.0f * sunDirection.y, 0.0f, 1.0f) * kGodRayWeight * strength * fade;
                if (weight > 0) {
                    _godRays = true;
                    _shaftSun = simd_make_float4(u, v, weight, kGodRayStep);
                    _shaftColor = simd_make_float3(kGodRayColor[0], kGodRayColor[1], kGodRayColor[2]);
                }
            }
        }
        if (_hdr && _graphics.light_shafts && _underwater && _graphics.water) {
            const bool below = _underwater && _graphics.water;
            const simd_float3 sunDirection = simd_normalize(to_simd(_skyFrame.sun_direction));
            const float facing = simd_dot(sunDirection, simd_normalize(forward));
            const simd_float4 clip = simd_mul(frame.view_projection,
                                              simd_make_float4(_position + sunDirection * 100000.0f, 1.0f));
            const float strength = below ? 1.6f * smooth_step(-0.1f, 0.4f, facing) : gp::kShaftStrength * smooth_step(0.2f, 0.7f, facing);
            if (clip.w > 0 && strength > 0 && simd_length(to_simd(_glow.sun)) > 0) {
                const simd_float2 ndc = simd_make_float2(clip.x / clip.w, clip.y / clip.w);
                _shaftSun = simd_make_float4(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, strength, gp::kShaftDensity);
                _shaftColor = below ? to_simd(skyState.light) * simd_make_float3(0.45f, 0.8f, 0.9f)
                                    : to_simd(_glow.sun) / gp::kSunGlow;
            }
        }

        lap("setup");
        _lodView = gp::LodView{gp::Vec3{_position.x, _position.y, _position.z}, float(outputSize.height), _fovY * 180.0f / float(M_PI),
                               _lodModifier};
        [self activateSectors:frame.view_projection];
        [self cullWithFrustum:make_frustum(frame.view_projection) instanceBuffer:instanceBuffer];
        [self prepareActorFrame];
        [self updateMorphs:dt * 1000.0f];
        lap("cull");
        frame.shadow = simd_make_float4(0, 0, 0, 0);
        frame.restore = simd_make_float4(0, 0, 0, 0);
        _shadowStrength = 0;
        bool cascades = false;
        if (_deferred) {
            const bool sun = _skyFrame.sun_light.y >= -0.08f;
            const simd_float3 toLight = simd_normalize(to_simd(sun ? _skyFrame.sun_light : _skyFrame.moon_light));
            const bool shadows = _shadowMap != nil;
            const gp::SunComposite preset =
                gp::sun_composite(_clockMinutes, gp::sky_day_variant(_clockMinutes, day, _skyFrameCounts), shadows);
            const float t = std::tan(_fovY * 0.5f);
            _composite.ray_x = frame.camera_right * (t * _aspect);
            _composite.ray_y = frame.camera_up * t;
            _composite.ray_z = frame.camera_forward;
            _composite.light = simd_make_float4(toLight, 1.0f);
            _composite.light_color = simd_make_float4(preset.light.x, preset.light.y, preset.light.z, preset.light_scale);
            _composite.min_shadow = simd_make_float4(preset.min_shadow.x, preset.min_shadow.y, preset.min_shadow.z, 0.0f);
            _composite.strength = simd_make_float4(preset.shadow_strength, preset.shadow_ao, preset.world_ao,
                                                   gp::sun_strength(_rainWeight, _skyFrame.sun_light.y));
            _composite.weather = simd_make_float4(0.0f, std::clamp(_rainWeight, 0.0f, 1.0f), shadows ? 1.0f : 0.0f, 0.0f);
            if (shadows) {
                const simd_float3 look = simd_make_float3(frame.camera_forward.x, frame.camera_forward.y, frame.camera_forward.z);
                for (int k = 1; k >= 0; --k) {
                    frame.shadow_matrix[k] = [self sunCascade:k light:toLight forward:look];
                    const simd_float4x4 matrix = frame.shadow_matrix[k];
                    const FrameUniforms copy = frame;
                    const float time = float(now - _startTime);
                    [self encodeJob:^(id<MTLCommandBuffer> buffer) {
                        [self encodeSunCascade:k matrix:matrix frame:copy commands:buffer now:time];
                    }];
                }
                frame.shadow = simd_make_float4(0, 0, kShadowFilter[0] / float(_shadowSize), kShadowFilter[1] / float(_shadowSize));
                _shadowNear = frame.shadow_matrix[0];
                _shadowTexel = 2.0f * kShadowExtent[0] / float(_shadowSize);
                cascades = true;
            }
        }
        if (_shadowMap && !_underwater) {
            const bool sun = _skyFrame.sun_light.y > 0.02f;
            const simd_float3 toLight = simd_normalize(to_simd(sun ? _skyFrame.sun_light : _skyFrame.moon_light));
            const float elevation = std::clamp(toLight.y * 5.0f, 0.0f, 1.0f);
            const float source = sun ? std::clamp(_skyFrame.sun_alpha, 0.0f, 1.0f) : 0.45f * std::clamp(_skyFrame.moon_alpha, 0.0f, 1.0f);
            const float strength = kShadowStrength * source * elevation * (1.0f - std::clamp(_rainWeight, 0.0f, 1.0f));
            if (strength > 0.02f) {
                if (!cascades) {
                    const simd_float3 look = simd_make_float3(frame.camera_forward.x, frame.camera_forward.y, frame.camera_forward.z);
                    for (int k = 1; k >= 0; --k) {
                        frame.shadow_matrix[k] = [self sunCascade:k light:toLight forward:look];
                        const simd_float4x4 matrix = frame.shadow_matrix[k];
                        const FrameUniforms copy = frame;
                        const float time = float(now - _startTime);
                        [self encodeJob:^(id<MTLCommandBuffer> buffer) {
                            [self encodeSunCascade:k matrix:matrix frame:copy commands:buffer now:time];
                        }];
                    }
                }
                const float texels[2] = {2.0f * kShadowExtent[0] / float(_shadowSize), 2.0f * kShadowExtent[1] / float(_shadowSize)};
                frame.shadow = simd_make_float4(strength, 0, kShadowFilter[0] / float(_shadowSize), kShadowFilter[1] / float(_shadowSize));
                _shadowNear = frame.shadow_matrix[0];
                _shadowTexel = texels[0];
                _shadowStrength = strength;
                if (_graphics.replace_baked_shadows && _scene->baked_sun.valid) {
                    frame.restore = simd_make_float4(std::min(strength / kShadowStrength, 1.0f), kRestoreFade[0], kRestoreFade[1], 0);
                }
            }
        }
        lap("shadows");
        _restore = frame.restore.x;
        if (_deferred) [self collectLightVolumes:make_frustum(frame.view_projection)];
        {
            DynamicLights frameLights{};
            [self collectLights:frameLights frustum:make_frustum(frame.view_projection)];
            _frameLights = frameLights;
            [self buildLightTiles:size matrix:frame.view_projection];
        }
        if (_deferred) {
            const FrameUniforms copy = frame;
            const float time = float(now - _startTime);
            [self encodeJob:^(id<MTLCommandBuffer> buffer) {
                [self prepareLightCubes:buffer frame:copy now:time];
            }];
        } else {
            [self encodeFlameCubes:commands frame:frame];
            [self encodePointShadows:commands frame:frame dt:dt];
        }
        lap("lights");
        frame.viewport = simd_make_float4(1.0f / float(size.width), 1.0f / float(size.height), 0, 0);
        [self encodeAtmosphere:commands frame:frame];
        [self encodeWaterProbes:commands frame:frame];
        frame.water_plane = simd_make_float4(0, 0, 0, 1.0f);
        lap("reflection");
        RoomLights roomLights{};
        {
            const float dayLight = 0.299f * skyState.light.x + 0.587f * skyState.light.y + 0.114f * skyState.light.z;
            const float night = 1.0f - std::clamp((dayLight - 0.3f) / 0.5f, 0.0f, 1.0f);
            [self collectRoomLights:roomLights frustum:make_frustum(frame.view_projection) night:night];
            [self buildSpillTiles:roomLights];
        }
        auto bindScene = [&](id<MTLRenderCommandEncoder> target) {
            [self bindAtmosphere:target];
            [target setFragmentTexture:_shadowMap atIndex:9];
            if (_shadowSampler) [target setFragmentSamplerState:_shadowSampler atIndex:2];
            [target setVertexBytes:&frame length:sizeof(frame) atIndex:1];
            [target setFragmentBytes:&frame length:sizeof(frame) atIndex:1];
            [target setFragmentTexture:_lightmaps atIndex:1];
            id<MTLTexture> environment = _environmentSlot < _textures.size() ? _textures[_environmentSlot] : nil;
            [target setFragmentTexture:environment ?: _black atIndex:2];
            id<MTLTexture> waterEnvironment = _waterEnvironmentSlot < _textures.size() ? _textures[_waterEnvironmentSlot] : nil;
            [target setFragmentTexture:waterEnvironment ?: _black atIndex:3];
            [target setFragmentSamplerState:_albedoSampler atIndex:0];
            [target setFragmentSamplerState:_lightmapSampler atIndex:1];
            id<MTLTexture> waterDetail = _waterDetailSlot < _textures.size() ? _textures[_waterDetailSlot] : nil;
            [target setFragmentTexture:waterDetail ?: _black atIndex:6];
            [target setFragmentBytes:&_frameLights length:sizeof(_frameLights) atIndex:6];
            [target setFragmentBuffer:_lightTiles[_frameIndex] offset:0 atIndex:9];
            [target setFragmentBytes:&_pointShadows length:sizeof(_pointShadows) atIndex:8];
            [target setFragmentTexture:_pointMap atIndex:10];
            [target setFragmentTexture:_pointStatic atIndex:11];
            [target setFragmentTexture:_flameCubes atIndex:12];
            [target setFragmentTexture:_groundMap ?: _black atIndex:13];
            [target setFragmentBytes:&roomLights length:sizeof(roomLights) atIndex:7];
            [target setFrontFacingWinding:MTLWindingCounterClockwise];
        };
        _deepWaterFrame = _deepWaterPipeline && _hdr && _waterScene && _waterDepth && _depthResolved && !_underwater &&
                        [self waterVisible];
        const MTLStoreAction depthStore = pass.depthAttachment.storeAction;
        if (_deepWaterFrame) {
            if (_hdrMultisample) pass.colorAttachments[0].storeAction = MTLStoreActionStoreAndMultisampleResolve;
            pass.depthAttachment.storeAction =
                _sampleCount > 1 ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionStore;
            if (pass.colorAttachments[1].texture) pass.colorAttachments[1].storeAction = MTLStoreActionStore;
        }
        dispatch_group_wait(_encodeGroup, DISPATCH_TIME_FOREVER);
        lap("workers");
        const MTLCullMode worldCull = std::getenv("GP_NO_CULL") ? MTLCullModeNone : MTLCullModeBack;
        if (!_prepass && !std::getenv("GP_SERIAL_SCENE")) {
            if (_profiler) [_profiler attach:pass name:"scene"];
            parallel = [commands parallelRenderCommandEncoderWithDescriptor:pass];
        }
        if (parallel) {
            parallel.label = @"scene";
            id<MTLRenderCommandEncoder> worldEncoder = [parallel renderCommandEncoder];
            id<MTLRenderCommandEncoder> objectEncoder = [parallel renderCommandEncoder];
            id<MTLRenderCommandEncoder> actorEncoder = [parallel renderCommandEncoder];
            encoder = [parallel renderCommandEncoder];
            for (id<MTLRenderCommandEncoder> target : {worldEncoder, objectEncoder, actorEncoder, encoder}) {
                bindScene(target);
                [target setDepthStencilState:_depthWrite];
                [target setFrontFacingWinding:MTLWindingCounterClockwise];
                [target setCullMode:target == worldEncoder ? worldCull : MTLCullModeNone];
            }
            lap("scene setup");
            const Frustum view = make_frustum(frame.view_projection);
            const float time = float(now - _startTime);
            id<MTLBuffer> bones = _boneBuffers[_frameIndex];
            dispatch_group_async(_encodeGroup, _encodeQueue, ^{
                [self drawObjectsWithBlend:true encoder:objectEncoder instanceBuffer:instanceBuffer];
                [objectEncoder endEncoding];
            });
            dispatch_group_async(_encodeGroup, _encodeQueue, ^{
                [self drawActorsWithFrustum:view encoder:actorEncoder boneBuffer:bones time:time];
                [actorEncoder endEncoding];
            });
            [self drawWorldRanges:_visibleWorldRanges[0] encoder:worldEncoder];
            [worldEncoder endEncoding];
            lap("world");
            dispatch_group_wait(_encodeGroup, DISPATCH_TIME_FOREVER);
            [encoder setCullMode:worldCull];
        } else {
            encoder = [self encoder:commands pass:pass name:"scene"];
            bindScene(encoder);
            [encoder setDepthStencilState:_depthWrite];
            [encoder setFrontFacingWinding:MTLWindingCounterClockwise];
            [encoder setCullMode:worldCull];
            lap("scene setup");
            if (_prepass) {
                tPass.prepass = true;
                [self drawWorldRanges:_visibleWorldRanges[0] encoder:encoder];
                [encoder setCullMode:MTLCullModeNone];
                [self drawObjectsWithBlend:true encoder:encoder instanceBuffer:instanceBuffer];
                tPass.prepass = false;
                [encoder setCullMode:worldCull];
                [encoder setDepthStencilState:_depthEqual];
                lap("prepass");
            }
            [self drawWorldRanges:_visibleWorldRanges[0] encoder:encoder];
            lap("world");
            [encoder setCullMode:MTLCullModeNone];
            [self drawObjectsWithBlend:true encoder:encoder instanceBuffer:instanceBuffer];
            lap("objects");
            [self drawActorsWithFrustum:make_frustum(frame.view_projection)
                                encoder:encoder
                             boneBuffer:_boneBuffers[_frameIndex]
                                   time:float(now - _startTime)];
        }
        lap("actors");
        if (_deferred) {
            [encoder setDepthStencilState:_depthWrite];
            [encoder setCullMode:MTLCullModeNone];
            [self drawObjects:_fadeDraws pass:ObjectPass::Opaque encoder:encoder instanceBuffer:instanceBuffer];
            [encoder setRenderPipelineState:_compositePipeline];
            [encoder setDepthStencilState:_depthAlways];
            [encoder setCullMode:MTLCullModeNone];
            [encoder setFragmentBytes:&_composite length:sizeof(_composite) atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            if (_lightVolumePipeline && !_lightVolumes.empty()) {
                [encoder setRenderPipelineState:_lightVolumePipeline];
                [encoder setFragmentTexture:_cubeSlots atIndex:22];
                [encoder setFragmentTexture:_cubePool atIndex:23];
                [encoder setDepthStencilState:_depthBehind];
                [encoder setDepthClipMode:MTLDepthClipModeClamp];
                [encoder setVertexBuffer:_lightSphere offset:0 atIndex:0];
                for (const LightVolume& light : _lightVolumes) {
                    [encoder setVertexBytes:&light length:sizeof(light) atIndex:3];
                    [encoder setFragmentBytes:&light length:sizeof(light) atIndex:3];
                    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:_lightSphereCount];
                }
                [encoder setDepthClipMode:MTLDepthClipModeClip];
            }
            [encoder setDepthStencilState:_depthWrite];
            lap("composite");
        }
        [self drawSky:_skyFrame fog:fog frame:frame encoder:encoder];
        [self drawPortals:encoder];
        lap("sky");
        [encoder setCullMode:MTLCullModeNone];
        [encoder setDepthStencilState:_depthWrite];
        [self drawObjects:_fadeDraws pass:_deferred ? ObjectPass::Blended : ObjectPass::Fading encoder:encoder instanceBuffer:instanceBuffer];
        if (_deepWaterFrame) {
            [encoder endEncoding];
            if (parallel) {
                [parallel endEncoding];
                parallel = nil;
            }
            id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
            blit.label = @"water copy";
            [blit copyFromTexture:_hdrColor toTexture:_waterScene];
            [blit copyFromTexture:_depthResolved toTexture:_waterDepth];
            [blit endEncoding];
            MTLRenderPassDescriptor* second = [MTLRenderPassDescriptor renderPassDescriptor];
            second.colorAttachments[0].texture = pass.colorAttachments[0].texture;
            second.colorAttachments[0].resolveTexture = pass.colorAttachments[0].resolveTexture;
            second.colorAttachments[0].loadAction = MTLLoadActionLoad;
            second.colorAttachments[0].storeAction = _hdrMultisample ? MTLStoreActionMultisampleResolve : MTLStoreActionStore;
            second.depthAttachment.texture = pass.depthAttachment.texture;
            second.depthAttachment.resolveTexture = pass.depthAttachment.resolveTexture;
            second.depthAttachment.depthResolveFilter = pass.depthAttachment.depthResolveFilter;
            second.depthAttachment.loadAction = MTLLoadActionLoad;
            second.depthAttachment.storeAction = depthStore;
            if (pass.colorAttachments[1].texture) {
                second.colorAttachments[1].texture = pass.colorAttachments[1].texture;
                second.colorAttachments[1].loadAction = MTLLoadActionLoad;
                second.colorAttachments[1].storeAction = MTLStoreActionDontCare;
            }
            [self attachGBuffer:second];
            encoder = [self encoder:commands pass:second name:"water"];
            frame.water_deep.w = 1.0f;
            bindScene(encoder);
            [self drawDeepWater:encoder cull:worldCull];
            lap("water");
        }
        [encoder setCullMode:MTLCullModeNone];

        if (_deepWaterPipeline && !_deepWaterFrame) {
            [self drawDeepWater:encoder cull:worldCull];
            lap("water");
        }
        [encoder setDepthStencilState:_depthRead];
        [encoder setCullMode:worldCull];
        [self drawWorldRanges:_visibleWorldRanges[1] encoder:encoder];
        [encoder setCullMode:MTLCullModeNone];
        [self drawObjectsWithBlend:false encoder:encoder instanceBuffer:instanceBuffer];
        lap("blended");
        [self drawSpritesWithFrustum:make_frustum(frame.view_projection)
                             encoder:encoder
                        vertexBuffer:_spriteVertices[_frameIndex]
                                time:float(now - _startTime)
                                  dt:dt
                            daylight:skyState.light];
        lap("sprites");
        if (!_graphics.enhanced && _screenBlendAlpha && _screenBlendAdd) [self drawScreenBlend:encoder dt:dt];
    }
    if (!encoder) encoder = [self encoder:commands pass:pass name:"scene"];
    [encoder endEncoding];
    if (parallel) [parallel endEncoding];
    if (_temporal && _scene && _motion) [self encodeMotion:commands];
    if (_hdr) {
        [self encodePost:commands view:view];
    }
    if (_upscale && _ldr && drawable) [self encodeUpscale:commands target:drawable.texture];
    if (_pictureRedirect && drawable) [self encodePicture:commands target:drawable.texture];
    if (drawable) [self encodeLabel:commands target:drawable.texture];
    lap("post");
    if (_capturePath && !_captured && now - _startTime >= _captureAfter) {
        _captured = true;
        [self captureTexture:drawable.texture commands:commands];
    }
    if (_snapshotHandler && drawable && !drawable.texture.framebufferOnly) {
        [self snapshotTexture:drawable.texture commands:commands done:_snapshotHandler];
        _snapshotHandler = nil;
    }
    [commands presentDrawable:drawable];
    if (_profiler) {
        [_profiler triangles:_drawnTriangles draws:_drawCalls];
        const double waited = (drawableEnd - drawableStart) + (semaphoreEnd - semaphoreStart);
        [_profiler endFrame:commands cpu:(CACurrentMediaTime() - now - waited) * 1000.0 wait:waited * 1000.0];
    }

    dispatch_semaphore_t semaphore = _frameSemaphore;
    __weak WorldRenderer* weakSelf = self;
    [commands addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
        WorldRenderer* strongSelf = weakSelf;
        if (strongSelf && buffer.GPUEndTime > buffer.GPUStartTime) {
            const float ms = float((buffer.GPUEndTime - buffer.GPUStartTime) * 1000.0);
            strongSelf->_gpuMilliseconds = ms;
            const float average = strongSelf->_gpuAverage.load();
            strongSelf->_gpuAverage = average > 0 ? average * 0.98f + ms * 0.02f : ms;
        }
        dispatch_semaphore_signal(semaphore);
    }];
    [commands commit];
    [self reportStats:now];
}

- (void)captureTexture:(id<MTLTexture>)texture commands:(id<MTLCommandBuffer>)commands {
    const NSUInteger width = texture.width;
    const NSUInteger height = texture.height;
    id<MTLBuffer> buffer = [_device newBufferWithLength:width * height * 4 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit copyFromTexture:texture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(width, height, 1)
                        toBuffer:buffer
               destinationOffset:0
          destinationBytesPerRow:width * 4
        destinationBytesPerImage:width * height * 4];
    [blit endEncoding];
    NSString* path = _capturePath;
    const float gpu = _gpuAverage;
    [commands addCompletedHandler:^(id<MTLCommandBuffer>) {
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef context =
            CGBitmapContextCreate(buffer.contents, width, height, 8, width * 4, space,
                                  kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
        CGImageRef image = CGBitmapContextCreateImage(context);
        CGImageDestinationRef destination = CGImageDestinationCreateWithURL(
            (__bridge CFURLRef)[NSURL fileURLWithPath:path], CFSTR("public.png"), 1, nullptr);
        if (destination && image) {
            CGImageDestinationAddImage(destination, image, nullptr);
            CGImageDestinationFinalize(destination);
            NSLog(@"GothicPort: captured %@ gpu %.2f ms", path, gpu);
        }
        if (destination) CFRelease(destination);
        if (image) CGImageRelease(image);
        CGContextRelease(context);
        CGColorSpaceRelease(space);
    }];
}

- (void)snapshotNextFrame:(void (^)(UIImage*))done {
    _snapshotHandler = [done copy];
}

- (void)snapshotTexture:(id<MTLTexture>)texture commands:(id<MTLCommandBuffer>)commands done:(void (^)(UIImage*))done {
    const NSUInteger width = texture.width;
    const NSUInteger height = texture.height;
    if (texture.pixelFormat != MTLPixelFormatBGRA8Unorm && texture.pixelFormat != MTLPixelFormatBGRA8Unorm_sRGB) {
        dispatch_async(dispatch_get_main_queue(), ^{ done(nil); });
        return;
    }
    id<MTLBuffer> buffer = [_device newBufferWithLength:width * height * 4 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit copyFromTexture:texture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(width, height, 1)
                        toBuffer:buffer
               destinationOffset:0
          destinationBytesPerRow:width * 4
        destinationBytesPerImage:width * height * 4];
    [blit endEncoding];
    [commands addCompletedHandler:^(id<MTLCommandBuffer>) {
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef source = CGBitmapContextCreate(buffer.contents, width, height, 8, width * 4, space,
                                                    kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
        CGImageRef full = CGBitmapContextCreateImage(source);
        const size_t thumbWidth = kSnapshotWidth;
        const size_t thumbHeight = std::max<size_t>(1, height * thumbWidth / std::max<NSUInteger>(width, 1));
        CGContextRef small = CGBitmapContextCreate(nullptr, thumbWidth, thumbHeight, 8, 0, space,
                                                   kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
        UIImage* image = nil;
        if (full && small) {
            CGContextSetInterpolationQuality(small, kCGInterpolationHigh);
            CGContextDrawImage(small, CGRectMake(0, 0, thumbWidth, thumbHeight), full);
            CGImageRef scaled = CGBitmapContextCreateImage(small);
            if (scaled) {
                image = [UIImage imageWithCGImage:scaled];
                CGImageRelease(scaled);
            }
        }
        if (full) CGImageRelease(full);
        if (small) CGContextRelease(small);
        CGContextRelease(source);
        CGColorSpaceRelease(space);
        dispatch_async(dispatch_get_main_queue(), ^{ done(image); });
    }];
}

- (void)reportStats:(CFTimeInterval)now {
    ++_statsFrames;
    if (_statsStart == 0) {
        _statsStart = now;
        return;
    }
    const CFTimeInterval elapsed = now - _statsStart;
    if (elapsed < 0.5 || !self.statsHandler || !_scene) {
        return;
    }
    NSString* stats = [NSString
        stringWithFormat:@"%@ %02d:%02d  %.0f fps  gpu %.1f ms  %zuk tris  %zu draws  objects %zu/%zu  actors %zu/%zu  "
                         @"sprites %zu  textures %lu/%zu%@  rain %.2f\npos %.0f %.0f %.0f  far %.0f vob %.0f sky %.2f",
                         _worldName, _simulation ? int(_simulation->minutes_of_day()) / 60 : 0,
                         _simulation ? int(_simulation->minutes_of_day()) % 60 : 0, _statsFrames / elapsed, _gpuMilliseconds.load(), _drawnTriangles.load() / 1000,
                         _drawCalls.load(), _visibleInstances.size(), _scene->instances.size(), _visibleActors,
                         _actors ? _actors->actors.size() : 0, _drawnSprites, (unsigned long)_texturesLoaded,
                         _textures.size(), _bcSupported ? @" (BC)" : @"", _rainWeight, _position.x, _position.y,
                         _position.z, _farClip, _vobFar, _zoneState.sky_scale];
    if (_hero) {
        stats = [stats stringByAppendingFormat:@"  hero %s %.0f cm/s x%.2f", gp::hero_state_name(_hero->status().state),
                                               _hero->speed(), _hero->speed_scale()];
    }
    if (_prepass) stats = [stats stringByAppendingString:@"  prepass"];
    if (_focusName) {
        const char* kind = _focus.kind == gp::FocusKind::Npc ? "npc" : (_focus.kind == gp::FocusKind::Item ? "item" : "mob");
        stats = [stats stringByAppendingFormat:@"  focus %s %@ %.0f cm", kind, _focusName, _focus.distance];
    }
    if (_simulation && _simulation->agent_count() > 0 && std::getenv("GP_SHOW_NPC")) {
        const simd_float3 ahead = _position + [self forward] * 500.0f;
        const std::string line = _simulation->describe(_simulation->nearest_agent(gp::Vec3{ahead.x, ahead.y, ahead.z}));
        stats = [stats stringByAppendingFormat:@"\n%s", line.c_str()];
    }
    self.statsHandler(stats);
    _statsStart = now;
    _statsFrames = 0;
}

@end
