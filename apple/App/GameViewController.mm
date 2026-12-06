#import "GameViewController.h"
#import "Audio.h"
#import "Haptics.h"
#import "GameOptions.h"
#import "GameVideo.h"
#import "Controls.h"
#import "GameUi.h"
#import "GameFiles.h"
#import "GameUiBridge.h"

#import <MetalKit/MetalKit.h>

#import "WorldRenderer.h"
#if TARGET_OS_MACCATALYST
#import "MacInput.h"
#import "MacResolution.h"
#endif

#include "gp/font.h"
#include "gp/graphics.h"
#include "gp/rooms.h"
#include "gp/scene_cache.h"
#include "gp/smooth.h"
#include "gp/terrain.h"
#include "gp/sunlight.h"

#include <span>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <limits>
#include "gp/actor.h"
#include "gp/daedalus.h"
#include "gp/effects.h"
#include "gp/focus.h"
#include "gp/game_state.h"
#include "gp/population.h"
#include "gp/light.h"
#include "gp/npc_ai.h"
#include "gp/scene.h"
#include "gp/sky.h"
#include "gp/vfs.h"
#include "gp/script_libraries.h"
#include "gp/track_music.h"
#include "gp/world.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

#if !TARGET_OS_MACCATALYST
constexpr int32_t kDeathTextSeconds = 2;
#endif
constexpr CGFloat kThumbnailQuality = 0.8;
constexpr float kSaveCaptured = 0.12f;
constexpr float kSaveEncoded = 0.4f;
constexpr float kSaveWritten = 0.97f;
constexpr NSTimeInterval kSaveMinimum = 1.2;
constexpr NSTimeInterval kSaveTick = 1.0 / 30.0;
constexpr float kSpellNameSeconds = 2.0f;
constexpr CFTimeInterval kWeaponLongPress = 0.8;
constexpr CFTimeInterval kBattleAttackLongPress = 0.75;
constexpr uint32_t kDebugAttrHealth = 0;
constexpr uint32_t kDebugAttrHealthMax = 1;
constexpr uint32_t kDebugAttrMana = 2;
constexpr uint32_t kDebugAttrManaMax = 3;
constexpr uint32_t kDebugAttrStrength = 4;
constexpr uint32_t kDebugAttrDexterity = 5;
constexpr int32_t kDebugHealth = 5000;
constexpr int32_t kDebugMana = 100000;
constexpr int32_t kDebugStrength = 300;
constexpr int32_t kDebugFightSkill = 100;
constexpr int32_t kDebugFightRank = 2;
constexpr int32_t kDebugLearnPoints = 500;
constexpr int32_t kDebugCircle = 6;
constexpr CGFloat kStickRadius = 70.0;
constexpr float kSensitivityDefault = 0.5f;

float touch_look_sensitivity(float value) {
    return (value * 0.05f + 0.125f) / (kSensitivityDefault * 0.05f + 0.125f);
}

float touch_stick_sensitivity(float value) {
    return (value * 0.7f + 0.1f) / (kSensitivityDefault * 0.7f + 0.1f);
}
constexpr NSInteger kLoadingWorldSteps = 13;
constexpr NSInteger kLoadingSteps = 24;
constexpr double kExitSessionWait = 1.0;
constexpr NSInteger kExitNone = 0;
constexpr NSInteger kExitSession = 1;
constexpr NSInteger kExitGame = 2;
constexpr double kLockpickPoll = 0.1;
constexpr CGFloat kDebugColumnTop = 112.0;
constexpr float kTestActorSpacing = 140.0f;

void build_test_actors(const gp::World& world, const gp::Vfs& vfs, gp::ActorScene& scene, const gp::StaticLight& light) {
    const char* requested = std::getenv("GP_TEST_ACTORS");
    if (!requested) {
        return;
    }
    gp::ActorAsset human;
    std::string error;
    if (!gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", human, &error, {}, {},
                              scene.smooth_meshes)) {
        NSLog(@"GothicPort: test actor failed: %s", error.c_str());
        return;
    }
    scene.assets.push_back(std::move(human));

    float x = world.start.position.x;
    float z = world.start.position.z;
    float yaw = std::atan2(world.start.forward.x, world.start.forward.z);
    float y = world.start.position.y + 100.0f;
    if (const char* at = std::getenv("GP_ACTORS_AT")) {
        std::sscanf(at, "%f %f %f %f", &x, &y, &z, &yaw);
    }

    const int count = std::max(1, std::atoi(requested));
    const int columns = std::max(1, int(std::ceil(std::sqrt(float(count)))));
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    for (int i = 0; i < count; ++i) {
        const float across = (i % columns - (columns - 1) * 0.5f) * kTestActorSpacing;
        const float along = float(i / columns) * kTestActorSpacing;
        gp::Actor actor;
        actor.phase = float(i) * 0.37f;
        actor.transform.position = gp::Vec3{x + c * across + s * along, y, z - s * across + c * along};
        actor.transform.rotation = {c, 0, s, 0, 1, 0, -s, 0, c};
        float ground = 0;
        uint32_t color = gp::kNeutralLight;
        if (light.ground(actor.transform.position, 1000.0f, ground, color)) {
            actor.transform.position.y = ground;
        }
        actor.light = color;
        scene.assign_default_materials(actor);
        scene.actors.push_back(actor);
    }
}

std::string scene_cache_path(NSString* world, NSString* cacheDirectory) {
    if (NSProcessInfo.processInfo.environment[@"GP_NO_CACHE"]) return {};
    NSString* caches = NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES).firstObject;
    NSString* directory = cacheDirectory ?: [caches stringByAppendingPathComponent:@"SceneCache"];
    if (!directory) return {};
    [NSFileManager.defaultManager createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:nil];
    return [directory stringByAppendingPathComponent:[world.uppercaseString stringByAppendingString:@".scene"]].UTF8String;
}

uint64_t scene_cache_key(const gp::SceneGeometry& scene, const gp::GraphicsSettings& graphics) {
    NSDictionary* attributes = [NSFileManager.defaultManager attributesOfItemAtPath:NSBundle.mainBundle.executablePath error:nil];
    const uint64_t build[3] = {attributes.fileSize, uint64_t(attributes.fileModificationDate.timeIntervalSince1970 * 1000.0),
                               (graphics.terrain_smoothing ? 1u : 0u) | (graphics.ground_blend ? 2u : 0u) |
                                   (graphics.round_objects ? 4u : 0u) |
                                   (graphics.shadows && graphics.replace_baked_shadows ? 8u : 0u)};
    return gp::scene_input_hash(scene, gp::hash_bytes(build, sizeof(build)));
}

struct SceneProcessing {
    std::string cache_path;
    uint64_t cache_key = 0;
};

uint32_t scene_processing_key(const gp::GraphicsSettings& graphics) {
    const bool smooth = graphics.terrain_smoothing || graphics.ground_blend;
    return (graphics.terrain_smoothing ? 1u : 0u) | (graphics.ground_blend ? 2u : 0u) | (smooth && graphics.round_objects ? 4u : 0u) |
           (graphics.shadows && graphics.replace_baked_shadows ? 8u : 0u);
}

SceneProcessing process_scene(const std::shared_ptr<gp::SceneGeometry>& scene, const gp::World& world,
                              const gp::GraphicsSettings& graphics, NSString* worldName, NSString* cacheDirectory,
                              const std::function<void(const char*)>& mark) {
    SceneProcessing result;
    const std::string cachePath = graphics.enhanced ? scene_cache_path(worldName, cacheDirectory) : std::string();
    const uint64_t cacheKey = cachePath.empty() ? 0 : scene_cache_key(*scene, graphics);
    result.cache_path = cachePath;
    result.cache_key = cacheKey;
    bool shortOfMemory = false;
    const bool cached = !cachePath.empty() && gp::read_scene_cache(cachePath, cacheKey, *scene);
    if (!cachePath.empty()) mark(cached ? "cache" : "hash");
    if (!cached && (graphics.terrain_smoothing || graphics.ground_blend)) {
        gp::SmoothOptions options;
        if (!graphics.terrain_smoothing) {
            options.curve = false;
            options.objects = false;
            options.min_edge = std::numeric_limits<float>::max();
        }
        if (graphics.ground_blend) options.boundary_edge = 200.0f;
        options.round = graphics.round_objects;
        if (const char* shape = std::getenv("GP_TERRAIN_SHAPE")) options.loop = std::strcmp(shape, "pn") != 0;
        const gp::SceneGeometry before = graphics.terrain_smoothing ? gp::world_surface(*scene) : gp::SceneGeometry{};
        const gp::SmoothStats smoothed = gp::smooth_world(*scene, options);
        shortOfMemory = smoothed.out_of_memory;
        if (shortOfMemory) NSLog(@"GothicPort: smoothing stopped early, out of memory");
        if (graphics.terrain_smoothing) gp::settle_on_surface(before, *scene, world);
        mark("smooth");
    }
    if (!cached) {
        if (graphics.ground_blend) {
            gp::blend_ground(*scene);
            mark("blend");
        }
        gp::assign_rooms(*scene);
        mark("rooms");
        if (graphics.shadows && graphics.replace_baked_shadows) {
            gp::restore_scene_sunlight(*scene, gp::fit_baked_sun(world.mesh));
            mark("sun");
        }
        gp::refresh_lod(*scene);
        gp::weld_world(*scene);
        mark("weld");
        if (!cachePath.empty() && !shortOfMemory) {
            std::shared_ptr<const gp::SceneGeometry> written = scene;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
                std::string failure;
                if (!gp::write_scene_cache(cachePath, cacheKey, *written, &failure)) {
                    NSLog(@"GothicPort: scene cache: %s", failure.c_str());
                }
            });
        }
    }
    return result;
}

int start_minutes() {
    int minutes = 10 * 60;
    if (const char* time = std::getenv("GP_GAME_TIME")) {
        int hours = 10;
        int mins = 0;
        if (std::sscanf(time, "%d:%d", &hours, &mins) >= 1) minutes = hours * 60 + mins;
    }
    return minutes;
}

bool run_world_scripts(const std::string& game_dir, const std::string& world_file, gp::Population& population,
                       std::shared_ptr<gp::DaedalusScript>& script, std::unique_ptr<gp::DaedalusVm>& vm,
                       const gp::PopulateOptions& options = {}) {
    script = std::make_shared<gp::DaedalusScript>();
    vm.reset();
    std::string error;
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "GOTHIC.DAT"), &error);
    if (!file || !script->load(file->bytes(), &error)) {
        return false;
    }
    vm = std::make_unique<gp::DaedalusVm>(*script);
    gp::PopulateOptions with_dir = options;
    with_dir.game_dir = game_dir;
    const bool populated = gp::populate_world(*vm, world_file, population, with_dir);
    if (std::getenv("GP_NO_NPCS")) {
        for (gp::Npc& npc : population.npcs) {
            if (npc.script_instance) npc.script_instance->user = nullptr;
        }
        population.npcs.clear();
    }
    return populated;
}

void build_world_effects(const std::string& game_dir, const gp::World& world, const gp::Vfs& vfs,
                         gp::EffectScene& effects, const std::vector<std::string>& extra = {}) {
    std::string error;
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "PARTICLEFX.DAT"), &error);
    gp::DaedalusScript script;
    const bool loaded = file && script.load(file->bytes(), &error);
    std::vector<gp::LensFlareFxDef> flares;
    gp::read_lens_flares(game_dir, flares);
    std::vector<std::string> visuals;
    auto fx_file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "VISUALFX.DAT"), &error);
    gp::DaedalusScript fx_script;
    if (fx_file && fx_script.load(fx_file->bytes(), &error)) {
        auto library = std::make_shared<gp::VisualFxLibrary>();
        if (library->load(fx_script, &error)) {
            for (const gp::VisualFxDef& fx : library->definitions()) {
                visuals.push_back(fx.vis_name);
                for (const gp::VisualFxKeyDef& key : fx.keys) visuals.push_back(key.vis_name);
            }
            effects.visual_fx = std::move(library);
        }
    }
    visuals.push_back("PFX_DUST");
    for (const std::string& spark : gp::NpcSimulation::spark_names()) visuals.push_back(spark);
    visuals.insert(visuals.end(), extra.begin(), extra.end());
    gp::build_effects(world, vfs, loaded ? &script : nullptr, effects, &flares, &visuals);
    gp::read_light_presets(game_dir, effects.light_presets);
}

void give_test_items(gp::Inventory& bag, gp::ItemCatalog& catalog) {
    const char* list = std::getenv("GP_HERO_ITEMS");
    if (!list) return;
    std::string text(list);
    size_t start = 0;
    while (start <= text.size()) {
        const size_t comma = text.find(',', start);
        std::string token = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        start = comma == std::string::npos ? text.size() + 1 : comma + 1;
        const size_t colon = token.find(':');
        int32_t amount = 1;
        if (colon != std::string::npos) {
            amount = std::max(1, std::atoi(token.c_str() + colon + 1));
            token = token.substr(0, colon);
        }
        while (!token.empty() && token.front() == ' ') token.erase(token.begin());
        while (!token.empty() && token.back() == ' ') token.pop_back();
        if (token.empty()) continue;
        if (const gp::ItemDef* def = catalog.def(token)) bag.add(def->symbol, amount);
    }
}

}

@interface GameViewController () <ControlsDelegate, UIGestureRecognizerDelegate>
@end

#if TARGET_OS_MACCATALYST
@interface GameViewController () <MacInputHost>
@end
#endif

@implementation GameViewController {
    ControlsView* _controls;
#if TARGET_OS_MACCATALYST
    MacInput* _macInput;
#endif
    BOOL _loadOnAppear;
    NSInteger _exitPending;
    std::shared_ptr<gp::GameState> _restore;
    NSString* _worldFile;
    double _playSeconds;
    CFTimeInterval _playStamp;
    UIImage* _thumbnail;
    GameUiLoadingView* _savingView;
    UILabel* _debugLabel;
    BOOL _changingLevel;
    BOOL _lockpicking;
    NSTimer* _lockTimer;
    ControlJumpRole _jumpPressRole;
    NSString* _gameDirectory;
    NSString* _world;
    NSString* _cacheDirectory;
    WorldRenderer* _renderer;
    GameUiView* _gameUi;
    GameUiBridge* _uiBridge;
    std::shared_ptr<gp::MobScene> _mobs;
    std::shared_ptr<gp::WorldTriggers> _triggers;
    std::shared_ptr<gp::Progression> _progression;
    int32_t _sneakTalent;
    BOOL _deathShown;
    std::shared_ptr<gp::ItemCatalog> _itemCatalog;
    gp::Inventory* _heroBag;
    std::shared_ptr<gp::NpcSimulation> _simulationRef;
    int32_t _heroMeleeItem;
    int32_t _heroRangedItem;
    NSInteger _lastWeaponSlot;
    CADisplayLink* _weaponKeyLink;
    CFTimeInterval _weaponKeyStart;
    BOOL _weaponKeyLong;
    BOOL _weaponKeyMagic;
    CFTimeInterval _actionKeyStart;
    BOOL _battleAttackUsed;
    std::shared_ptr<gp::Journal> _journal;
    std::shared_ptr<gp::Interaction> _interaction;
    std::shared_ptr<gp::World> _sceneWorld;
    std::shared_ptr<const gp::Vfs> _sceneVfs;
    std::shared_ptr<gp::SceneGeometry> _sceneData;
    std::vector<float> _settleApplied;
    uint32_t _sceneKey;
    NSString* _sceneWorldName;
    BOOL _sceneBuilding;
    UILabel* _statusLabel;
    GameUiLoadingView* _loadingView;
    NSMutableArray<dispatch_block_t>* _loadVideos;
    NSTimer* _textureTimer;
    NSTimeInterval _textureWait;
    UIButton* _closeButton;
    BOOL _worldShown;
    BOOL _worldStarted;
    UIView* _blackout;
    UITouch* _moveTouch;
    CGPoint _moveOrigin;
    UITouch* _lookTouch;
    CGPoint _lookLast;
    simd_float2 _lookScale;
    float _stickGain;
}

- (instancetype)initWithGameDirectory:(NSString*)gameDirectory {
    return [self initWithGameDirectory:gameDirectory world:nil cacheDirectory:nil];
}

- (instancetype)initWithGameDirectory:(NSString*)gameDirectory
                                world:(NSString*)world
                       cacheDirectory:(NSString*)cacheDirectory {
    self = [super initWithNibName:nil bundle:nil];
    if (self) {
        _gameDirectory = [gameDirectory copy];
        _world = [world copy];
        _cacheDirectory = [cacheDirectory copy];
    }
    return self;
}

- (void)loadView {
    MTKView* view = [[MTKView alloc] initWithFrame:CGRectZero device:MTLCreateSystemDefaultDevice()];
    view.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    view.preferredFramesPerSecond = 60;
    view.multipleTouchEnabled = YES;
    self.view = view;
}

- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];

    if (!_loadingView && !_worldShown && _worldStarted) [self setUpLoadingView];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_loadOnAppear) {
        _loadOnAppear = NO;
        [self loadWorld];
    }
    UIScreen* screen = self.view.window.windowScene.screen;
    [self applyFrameRate];
    if (const char* value = std::getenv("GP_RENDER_SCALE"); value && screen) {
        self.view.contentScaleFactor = screen.nativeScale * std::clamp(std::atof(value), 0.25, 1.0);
    }
}

- (void)ensureRenderer {
    if (_renderer) return;
    MTKView* view = (MTKView*)self.view;
    const CFTimeInterval rendererStart = CACurrentMediaTime();
    _renderer = [[WorldRenderer alloc] initWithView:view];
    [self applyPictureSettings];
    NSLog(@"GothicPort: renderer init ms %.0f", (CACurrentMediaTime() - rendererStart) * 1000.0);
    view.delegate = _renderer;
    __weak GameViewController* weakSelf = self;
    _renderer.waterHandler = ^(NSInteger role) {
        GameViewController* strongSelf = weakSelf;
        if (!strongSelf) return;
        [strongSelf->_controls setJumpRole:role == 1 ? ControlJumpRoleDive
                                           : role == 2 ? ControlJumpRoleSurface
                                                       : ControlJumpRoleJump];
        if (role != 2) strongSelf->_renderer.heroSurface = NO;
    };
    _renderer.breathHandler = ^(float breath, float maximum, BOOL diving) {
        GameViewController* strongSelf = weakSelf;
        if (!strongSelf) return;
        strongSelf->_uiBridge.breath = breath;
        strongSelf->_uiBridge.breathMax = maximum;
        strongSelf->_uiBridge.diving = diving;
    };
    _renderer.focusHandler = ^(NSString* name) {
        GameViewController* strongSelf = weakSelf;
        if (strongSelf) {
            [strongSelf->_controls setFocusActive:strongSelf->_renderer.focusActionable];
            [strongSelf->_controls setActionIcon:strongSelf->_renderer.actionIcon];
            strongSelf->_uiBridge.focusName = name;
            strongSelf->_uiBridge.focusAgent = strongSelf->_renderer.focusAgent;
        }
    };
    _renderer.statsHandler = ^(NSString* stats) {
        GameViewController* strongSelf = weakSelf;
        if (strongSelf) {
            [strongSelf->_controls setInterruptAvailable:strongSelf->_simulationRef && strongSelf->_simulationRef->transformed()];
            const BOOL monster = strongSelf->_renderer.heroMonster;
            [strongSelf->_controls setMonster:monster];
            strongSelf->_gameUi.stripsHidden = monster;
            [strongSelf->_controls setPadAvailable:strongSelf->_renderer.heroArmed && !strongSelf->_renderer.heroMagic && !monster];
            [strongSelf->_controls setTargetLocked:strongSelf->_renderer.targetLocked
                                         hasTarget:strongSelf->_renderer.focusAgent >= 0];
            if (strongSelf->_renderer.heroArmed) {
                strongSelf->_lastWeaponSlot = strongSelf->_renderer.heroMagic ? 2 : strongSelf->_renderer.heroRanged ? 1 : 0;
            }
            WorldRenderer* armed = strongSelf->_renderer;
            [strongSelf->_controls setWeaponSlot:!armed.heroArmed   ? -1
                                                 : armed.heroMagic  ? 2
                                                 : armed.heroRanged ? 1
                                                 : armed.heroFists && strongSelf->_heroMeleeItem >= 0 ? 1
                                                                                                      : 0];
            [strongSelf->_controls setMapAvailable:[strongSelf heroOwnsMap]];
            if (strongSelf->_renderer.heroDead && !strongSelf->_deathShown) {
                strongSelf->_deathShown = YES;
                [strongSelf->_gameUi openDeath];
                [strongSelf showDeathText];
            }
            const BOOL canSneak = [strongSelf heroCanSneak];
            [strongSelf->_controls setSneakAvailable:canSneak];
            if (!canSneak && strongSelf->_renderer.heroSneak) {
                strongSelf->_renderer.heroSneak = NO;
                [strongSelf->_controls setSneakActive:NO];
            }
            if (!strongSelf->_lockpicking) {
                [strongSelf->_controls setActionPad:strongSelf->_renderer.heroRanged ? ControlPadRanged : ControlPadFight];
            }
            [strongSelf->_controls setActionIcon:strongSelf->_renderer.actionIcon];
            [strongSelf refreshHeroWeapons];
            [strongSelf refreshWeaponIcons];
            if (strongSelf->_journal && strongSelf->_simulationRef) {
                const int minutes = int(strongSelf->_simulationRef->minutes_of_day());
                strongSelf->_journal->set_time(1 + strongSelf->_simulationRef->day(), minutes / 60, minutes % 60);
            }
            strongSelf->_statusLabel.text = std::getenv("GP_AUDIO_STATUS")
                                                ? [stats stringByAppendingFormat:@"\n%@", GameAudio.shared.statusLine]
                                                : stats;
        }
    };
}

- (void)viewDidLoad {
    [super viewDidLoad];
    MTKView* view = (MTKView*)self.view;
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(pauseForBackground)
                                               name:UIApplicationDidEnterBackgroundNotification
                                             object:nil];
    [self setUpStatusLabel];

    _blackout = [[UIView alloc] initWithFrame:view.bounds];
    _blackout.backgroundColor = UIColor.blackColor;
    _blackout.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _blackout.userInteractionEnabled = NO;
    [view addSubview:_blackout];

    _controls = [[ControlsView alloc] initWithFrame:view.bounds];
    _controls.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _controls.delegate = self;
    _controls.hidden = YES;
#if !TARGET_OS_MACCATALYST
    [view addSubview:_controls];
#endif
    UIPinchGestureRecognizer* pinch = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(pinched:)];
    pinch.delegate = self;
    pinch.cancelsTouchesInView = NO;
    pinch.delaysTouchesEnded = NO;
    [view addGestureRecognizer:pinch];
    __weak MTKView* weakView = view;
    __weak GameViewController* weakOwner = self;
    _gameUi = [GameUiView installInView:view
                          gameDirectory:_gameDirectory
                                  pause:^(BOOL paused) {
                                      GameViewController* inner = weakOwner;
                                      const BOOL pause = paused && (!inner || inner->_gameUi.pausesWorld);
                                      if (pause && inner && !weakView.paused) [inner takeThumbnail:weakView];
                                      weakView.paused = pause;
                                  }];
    if (_controls) [view bringSubviewToFront:_controls];
#if TARGET_OS_MACCATALYST
    _macInput = [[MacInput alloc] initWithHost:self view:view];
#endif

    __weak GameViewController* weakSelf = self;
    _gameUi.screenChanged = ^(BOOL open) {
        GameViewController* strongSelf = weakSelf;
        if (strongSelf) [strongSelf screenOpened:open];
    };
    __weak GameViewController* weakMenu = self;
    [self readControlOptions];
    _gameUi.settingChanged = ^(NSString* key, float value) {
        if ([key isEqualToString:@"music_volume"]) [GameAudio.shared setMusicVolume:value];
        if ([key isEqualToString:@"opt.SOUND.musicEnabled"]) {
            id volume = [NSUserDefaults.standardUserDefaults objectForKey:@"music_volume"];
            [GameAudio.shared setMusicVolume:volume ? [volume floatValue] : 1.0f];
        }
        if ([key hasPrefix:@"opt.VIDEO.zVid"]) [weakMenu applyPictureSettings];
        if ([key hasPrefix:@"opt.GAME."]) [weakMenu readControlOptions];
        if ([key isEqualToString:@"frame_rate"]) [weakMenu applyFrameRate];
        if ([key isEqualToString:@"enhanced_graphics"] || [key isEqualToString:kGraphicsOffKey] ||
            [key isEqualToString:kViewDistanceKey]) {
            [weakMenu applyGraphicsSettings];
        }
        if ([key isEqualToString:@"enhanced_controls"]) [weakMenu applyControlMode];
    };
    _gameUi.menuAction = ^(GameUiMenuAction action) {
        GameViewController* strongSelf = weakMenu;
        if (!strongSelf) return;
        if (action == GameUiMenuActionQuit) {
            if (strongSelf->_closeHandler) strongSelf->_closeHandler();
            return;
        }
        if (action == GameUiMenuActionQuickSave) {
            [strongSelf uiSaveSlot:0];
            return;
        }
        if (action == GameUiMenuActionQuickLoad) {
            [strongSelf uiLoadSlot:0];
            return;
        }
        if (action != GameUiMenuActionNewGame && action != GameUiMenuActionLoadGame) return;
        if (strongSelf->_worldStarted) {
            if (action == GameUiMenuActionNewGame && strongSelf->_newGameHandler) strongSelf->_newGameHandler();
            return;
        }
        strongSelf->_worldStarted = YES;
        [strongSelf->_gameUi closeScreen];
        if (!strongSelf->_loadingView) [strongSelf setUpLoadingView];
        dispatch_async(dispatch_get_main_queue(), ^{
            [weakMenu loadWorld];
        });
    };
    _gameUi.source = (id<GameUiSource>)self;
    __weak GameViewController* musicSelf = self;
    _gameUi.menuMusic = ^(NSString* theme, std::shared_ptr<gp::Vfs> vfs) {
        GameViewController* owner = musicSelf;
        if (!owner || owner->_worldStarted || !vfs) return;
        [GameAudio.shared startWithVfs:vfs gameDirectory:owner->_gameDirectory];
        [GameAudio.shared playMenuTheme:theme];
    };
    if ([GameViewController startedFromEnvironment] || _startsNewGame) {
        _worldStarted = YES;
        _loadOnAppear = YES;
    } else {
        [_gameUi openStartMenu];
    }
}

- (void)setUpStatusLabel {
    _statusLabel = [[UILabel alloc] init];
    _statusLabel.numberOfLines = 0;
    _statusLabel.font = [UIFont monospacedSystemFontOfSize:12 weight:UIFontWeightRegular];
    _statusLabel.textColor = UIColor.whiteColor;
    _statusLabel.backgroundColor = [UIColor colorWithWhite:0 alpha:0.5];
    _statusLabel.translatesAutoresizingMaskIntoConstraints = NO;
    _statusLabel.hidden = std::getenv("GP_STATUS") == nullptr;
    [self.view addSubview:_statusLabel];

    UILayoutGuide* safeArea = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [_statusLabel.leadingAnchor constraintEqualToAnchor:safeArea.leadingAnchor constant:12],
        [_statusLabel.topAnchor constraintEqualToAnchor:safeArea.topAnchor constant:12],
        [_statusLabel.trailingAnchor constraintLessThanOrEqualToAnchor:safeArea.trailingAnchor constant:-12],
    ]];
}

- (void)setUpEffectToggles {
    __weak GameViewController* weakSelf = self;
    UILayoutGuide* safeArea = self.view.safeAreaLayoutGuide;
    struct Place {
        NSString* name;
        float x, y, z, yaw;
        const char* waypoint;
    };
    const bool gothic1 = _simulationRef && _simulationRef->gothic1();
    std::vector<Place> places;
    if (gothic1) {
        places = {{@"Old Camp", 0, 0, 0, 0, "OCC_CHAPEL_UPSTAIRS"},
                  {@"New Camp", 0, 0, 0, 0, "NC_KDW_CAVE_CENTER"},
                  {@"Swamp Camp", 0, 0, 0, 0, "PSI_TEMPLE_COURT_GURU"},
                  {@"Demon tower", 0, 0, 0, 0, "DT_E2_06"}};
    } else {
        places = {{@"Xardas", 31648, 4356, -16080, -72.5f, nullptr}, {@"Port", 225, -128, -1433, 80.0f, nullptr}};
    }
    UIStackView* teleports = [[UIStackView alloc] init];
    teleports.axis = UILayoutConstraintAxisVertical;
    teleports.spacing = 6;
    teleports.alignment = UIStackViewAlignmentLeading;
    teleports.translatesAutoresizingMaskIntoConstraints = NO;
    for (const Place& place : places) {
        UIButtonConfiguration* configuration = [UIButtonConfiguration filledButtonConfiguration];
        configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
        configuration.baseBackgroundColor = [UIColor colorWithWhite:0 alpha:0.45];
        configuration.baseForegroundColor = UIColor.whiteColor;
        configuration.contentInsets = NSDirectionalEdgeInsetsMake(6, 10, 6, 10);
        configuration.title = place.name;
        const Place target = place;
        UIButton* button = [UIButton buttonWithConfiguration:configuration
                                               primaryAction:[UIAction actionWithHandler:^(UIAction* action) {
                                                   GameViewController* strongSelf = weakSelf;
                                                   if (!strongSelf) return;
                                                   if (!target.waypoint) {
                                                       [strongSelf->_renderer teleportHeroX:target.x y:target.y z:target.z yaw:target.yaw];
                                                       [strongSelf debugNote:target.name];
                                                       return;
                                                   }
                                                   gp::Vec3 position;
                                                   float yaw = 0;
                                                   if (!strongSelf->_simulationRef ||
                                                       !strongSelf->_simulationRef->waypoint_place(target.waypoint, position, yaw)) {
                                                       [strongSelf debugNote:[target.name stringByAppendingString:@": no point"]];
                                                       return;
                                                   }
                                                   [strongSelf->_renderer teleportHeroX:position.x
                                                                                      y:position.y
                                                                                      z:position.z
                                                                                    yaw:yaw * 180.0f / float(M_PI)];
                                                   [strongSelf debugNote:target.name];
                                               }]];
        [teleports addArrangedSubview:button];
    }
    {
        UIButtonConfiguration* configuration = [UIButtonConfiguration filledButtonConfiguration];
        configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
        configuration.baseBackgroundColor = [UIColor colorWithWhite:0 alpha:0.45];
        configuration.baseForegroundColor = UIColor.whiteColor;
        configuration.contentInsets = NSDirectionalEdgeInsetsMake(6, 10, 6, 10);
        configuration.title = @"Gear";
        UIButton* gear = [UIButton buttonWithConfiguration:configuration
                                             primaryAction:[UIAction actionWithHandler:^(UIAction* action) {
                                                 [weakSelf giveDebugGear];
                                             }]];
        [teleports addArrangedSubview:gear];
    }
    [self.view addSubview:teleports];
    [NSLayoutConstraint activateConstraints:@[
        [teleports.leadingAnchor constraintEqualToAnchor:safeArea.leadingAnchor constant:12],
        [teleports.topAnchor constraintEqualToAnchor:safeArea.topAnchor constant:kDebugColumnTop],
    ]];
    _debugLabel = [[UILabel alloc] init];
    _debugLabel.textColor = UIColor.whiteColor;
    _debugLabel.font = [UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightRegular];
    _debugLabel.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_debugLabel];
    [NSLayoutConstraint activateConstraints:@[
        [_debugLabel.leadingAnchor constraintEqualToAnchor:safeArea.leadingAnchor constant:12],
        [_debugLabel.topAnchor constraintEqualToAnchor:teleports.bottomAnchor constant:6],
    ]];
    UILabel* clock = [[UILabel alloc] init];
    clock.textColor = UIColor.whiteColor;
    clock.font = [UIFont monospacedDigitSystemFontOfSize:15 weight:UIFontWeightSemibold];
    clock.translatesAutoresizingMaskIntoConstraints = NO;
    UISlider* slider = [[UISlider alloc] init];
    slider.minimumValue = 0;
    slider.maximumValue = 1439;
    slider.value = _renderer.clockMinutes;
    slider.translatesAutoresizingMaskIntoConstraints = NO;
    auto show = [](UILabel* label, float minutes) {
        const int total = int(minutes);
        label.text = [NSString stringWithFormat:@"%02d:%02d", total / 60, total % 60];
    };
    show(clock, slider.value);
    __weak UISlider* weakSlider = slider;
    [slider addAction:[UIAction actionWithHandler:^(UIAction* action) {
                GameViewController* strongSelf = weakSelf;
                UISlider* control = weakSlider;
                if (!strongSelf || !control) return;
                [strongSelf->_renderer setClockMinutes:control.value];
                show(clock, control.value);
            }]
     forControlEvents:UIControlEventValueChanged];
    [self.view addSubview:slider];
    [self.view addSubview:clock];
    [NSLayoutConstraint activateConstraints:@[
        [slider.centerXAnchor constraintEqualToAnchor:safeArea.centerXAnchor],
        [slider.topAnchor constraintEqualToAnchor:safeArea.topAnchor constant:12],
        [slider.widthAnchor constraintEqualToConstant:320],
        [clock.leadingAnchor constraintEqualToAnchor:slider.trailingAnchor constant:12],
        [clock.centerYAnchor constraintEqualToAnchor:slider.centerYAnchor],
    ]];
}

- (void)setGodMode:(BOOL)on {
    if (_simulationRef) _simulationRef->set_god_mode(on);
    if (!_progression || !_simulationRef) return;
    const gp::Population& population = _simulationRef->population();
    const gp::DaedalusInstance* hero =
        population.hero < population.npcs.size() ? population.npcs[population.hero].script_instance : nullptr;
    _progression->set_protected(on ? hero : nullptr);
}

- (void)debugNote:(NSString*)text {
    if (!_debugLabel) return;
    _debugLabel.text = [NSString stringWithFormat:@"%@ | %@%@%@%@%@", text, _renderer.debugState,
                                                  _renderer.worldHeld ? @" held" : @"",
                                                  static_cast<MTKView*>(self.view).paused ? @" paused" : @"",
                                                  _loadingView ? @" loading" : @"", _savingView ? @" saving" : @""];
    NSLog(@"GothicPort: debug %@", _debugLabel.text);
}

- (void)giveDebugGear {
    if (!_heroBag || !_itemCatalog || !_simulationRef) {
        [self debugNote:@"Gear: no hero"];
        return;
    }
    struct Gear {
        const char* name;
        int32_t amount;
    };
    static const Gear kGear1[] = {
        {"VLK_ARMOR_M", 1}, {"STT_ARMOR_H", 1}, {"ORG_ARMOR_H", 1}, {"GRD_ARMOR_H", 1}, {"SLD_ARMOR_H", 1},
        {"TPL_ARMOR_H", 1}, {"GUR_ARMOR_H", 1}, {"KDF_ARMOR_H", 1}, {"KDW_ARMOR_H", 1}, {"EBR_ARMOR_H", 1},
        {"CRW_ARMOR_H", 1}, {"ORE_ARMOR_H", 1}, {"ITMW_1H_POKER_01", 1}, {"ITMW_1H_SWORD_01", 1},
        {"ITMW_1H_SWORD_BASTARD_04", 1}, {"ITMW_1H_WARHAMMER_03", 1}, {"ITMW_2H_SWORD_01", 1},
        {"ITMW_2H_SWORD_HEAVY_04", 1}, {"ITMW_2H_AXE_HEAVY_04", 1}, {"ITMW2HORCSWORD01", 1}, {"ITRW_BOW_SMALL_01", 1},
        {"ITRW_BOW_LONG_09", 1}, {"ITRW_BOW_WAR_05", 1}, {"ITRW_CROSSBOW_01", 1}, {"ITRW_CROSSBOW_04", 1},
        {"ITAMARROW", 200}, {"ITAMBOLT", 200}, {"ITARRUNELIGHT", 1}, {"ITARRUNEFIREBOLT", 1}, {"ITARRUNEHEAL", 1},
        {"ITARRUNEFIREBALL", 1}, {"ITARRUNEFIRESTORM", 1}, {"ITARRUNEFIRERAIN", 1}, {"ITARRUNETHUNDERBOLT", 1},
        {"ITARRUNETHUNDERBALL", 1}, {"ITARRUNECHAINLIGHTNING", 1}, {"ITARRUNEICECUBE", 1}, {"ITARRUNEICEWAVE", 1},
        {"ITARRUNEWINDFIST", 1}, {"ITARRUNESTORMFIST", 1}, {"ITARRUNESLEEP", 1}, {"ITARRUNECHARM", 1},
        {"ITARRUNECONTROL", 1}, {"ITARRUNETELEKINESIS", 1}, {"ITARRUNEPYROKINESIS", 1}, {"ITARRUNEDESTROYUNDEAD", 1},
        {"ITARRUNEBREATHOFDEATH", 1}, {"ITARRUNETELEPORT1", 1}, {"ITARRUNETELEPORT2", 1}, {"ITARRUNETELEPORT3", 1},
        {"ITARRUNETELEPORT5", 1}, {"ITARSCROLLTELEPORT4", 5}, {"ITARSCROLLSUMMONDEMON", 5},
        {"ITARSCROLLSUMMONGOLEM", 5}, {"ITARSCROLLSUMMONSKELETONS", 5}, {"ITARSCROLLARMYOFDARKNESS", 5},
        {"ITARSCROLLFEAR", 5}, {"ITARSCROLLBERZERK", 5}, {"ITARSCROLLSHRINK", 5}, {"ITARSCROLLTRFWOLF", 5},
        {"ITARSCROLLTRFBLOODFLY", 5}, {"ITARSCROLLTRFSCAVENGER", 5}, {"ITFO_POTION_HEALTH_03", 10},
        {"ITFO_POTION_MANA_03", 10}, {"ITFO_POTION_HASTE_03", 5}, {"ITFOAPPLE", 10}, {"ITFOLOAF", 5}, {"ITFOBEER", 5},
        {"ITKELOCKPICK", 20}, {"ITLSTORCH", 5}, {"ITMINUGGET", 1000}, {"ITWRWORLDMAP", 1}, {"ITWROCMAP", 1},
        {"ITWRNCMAP", 1}, {"ITWRPSIMAP", 1}, {"ITWR_BOOK_CIRCLE_01", 1}, {"ITWR_BLOODFLY_01", 1},
        {"ITWR_FIRE_LETTER_01", 1},
    };
    static const Gear kGear2[] = {
        {"ITAR_LEATHER_L", 1}, {"ITAR_MIL_M", 1}, {"ITAR_SLD_H", 1}, {"ITAR_PAL_H", 1}, {"ITAR_KDF_H", 1},
        {"ITAR_DJG_H", 1}, {"ITMW_1H_VLK_DAGGER", 1}, {"ITMW_1H_MIL_SWORD", 1}, {"ITMW_1H_PAL_SWORD", 1},
        {"ITMW_1H_SPECIAL_04", 1}, {"ITMW_RUNENSCHWERT", 1}, {"ITMW_2H_SLD_SWORD", 1}, {"ITMW_ZWEIHAENDER4", 1},
        {"ITMW_2H_SPECIAL_04", 1}, {"ITMW_BERSERKERAXT", 1}, {"ITRW_BOW_L_01", 1}, {"ITRW_BOW_H_04", 1},
        {"ITRW_ADDON_MAGICBOW", 1}, {"ITRW_CROSSBOW_L_01", 1}, {"ITRW_CROSSBOW_H_02", 1}, {"ITRW_ARROW", 200},
        {"ITRW_BOLT", 200}, {"ITRW_ADDON_FIREARROW", 50}, {"ITRW_ADDON_FIREBOW", 1}, {"ITRW_ADDON_MAGICARROW", 50},
        {"ITRW_ADDON_MAGICCROSSBOW", 1}, {"ITRW_ADDON_MAGICBOLT", 50}, {"ITRU_LIGHT", 1}, {"ITRU_FIREBOLT", 1}, {"ITRU_ZAP", 1},
        {"ITRU_LIGHTHEAL", 1}, {"ITRU_INSTANTFIREBALL", 1}, {"ITRU_ICEBOLT", 1}, {"ITRU_SUMWOLF", 1},
        {"ITRU_WINDFIST", 1}, {"ITRU_SLEEP", 1}, {"ITRU_ICECUBE", 1}, {"ITRU_THUNDERBALL", 1}, {"ITRU_FIRESTORM", 1},
        {"ITRU_SUMDEMON", 1}, {"ITRU_FIRERAIN", 1}, {"ITRU_PALHOLYBOLT", 1}, {"ITRU_WATERFIST", 1},
        {"ITRU_GREENTENTACLE", 1}, {"ITRU_TELEPORTXARDAS", 1}, {"ITSC_FIREBOLT", 5}, {"ITSC_SUMWOLF", 3},
        {"ITSC_TRFSHEEP", 3}, {"ITSC_TRFWOLF", 3}, {"ITSC_SHRINK", 3}, {"ITPO_HEALTH_03", 10}, {"ITPO_MANA_03", 10},
        {"ITPO_SPEED", 5}, {"ITFO_APPLE", 10}, {"ITFO_BREAD", 5}, {"ITFO_BEER", 5}, {"ITKE_LOCKPICK", 20},
        {"ITLSTORCH", 5}, {"ITMI_GOLD", 1000},
        {"ITWR_MAP_NEWWORLD", 1}, {"ITWR_MAP_NEWWORLD_CITY", 1}, {"ITWR_MAP_OLDWORLD", 1}, {"ITWR_MAP_ADDONWORLD", 1},
        {"ITWR_SCHULDENBUCH", 1}, {"ITWR_EINHANDBUCH", 1}, {"ITWR_ADDON_RUNEMAKING_KDF_CIRC1", 1},
        {"ITWR_PASSIERSCHEIN", 1}, {"ITWR_POSTER_MIS", 1}, {"ITWR_ADDON_WILLIAM_01", 1}, {"ITWR_KRAEUTERLISTE", 1},
        {"ITWR_STRSTONEPLATE1_ADDON", 1},
    };
    const bool gothic1 = _simulationRef->gothic1();
    for (const Gear& entry : gothic1 ? std::span<const Gear>(kGear1) : std::span<const Gear>(kGear2)) {
        if (const gp::ItemDef* def = _itemCatalog->def(entry.name)) _heroBag->add(def->symbol, entry.amount);
    }
    const gp::Population& population = _simulationRef->population();
    gp::DaedalusInstance* hero =
        population.hero < population.npcs.size() ? population.npcs[population.hero].script_instance : nullptr;
    if (hero && _progression) {
        gp::DaedalusVm& vm = _simulationRef->vm();
        auto raise = [&](uint32_t attribute, int32_t value) {
            const int32_t now = vm.get_int(*hero, "C_NPC.ATTRIBUTE", attribute);
            if (now < value) _progression->change_attribute(hero, int32_t(attribute), value - now);
        };
        raise(kDebugAttrHealthMax, kDebugHealth);
        raise(kDebugAttrHealth, kDebugHealth);
        raise(kDebugAttrManaMax, kDebugMana);
        raise(kDebugAttrMana, kDebugMana);
        raise(kDebugAttrStrength, kDebugStrength);
        raise(kDebugAttrDexterity, kDebugStrength);
        const gp::DaedalusScript& script = vm.script();
        const int32_t mage = script.index_of("NPC_TALENT_MAGE");
        const int32_t talent = mage >= 0 && !script.symbols[size_t(mage)].words.empty() ? script.symbols[size_t(mage)].words[0] : 7;
        _progression->set_talent(hero, talent, kDebugCircle);
        auto constant = [&](const char* name) {
            const int32_t symbol = script.index_of(name);
            return symbol >= 0 && !script.symbols[size_t(symbol)].words.empty() ? script.symbols[size_t(symbol)].words[0] : -1;
        };
        const auto setTalent = [&](const char* external, int32_t which, int32_t value) {
            const auto call = vm.external(external);
            if (!call) return;
            vm.push_instance(hero);
            vm.push_int(which);
            vm.push_int(value);
            call(vm);
        };
        for (const char* name : {"NPC_TALENT_1H", "NPC_TALENT_2H", "NPC_TALENT_BOW", "NPC_TALENT_CROSSBOW"}) {
            const int32_t fight = constant(name);
            if (fight < 0) continue;
            if (gothic1) {
                setTalent("NPC_SETTALENTSKILL", fight, kDebugFightRank);
                setTalent("NPC_SETTALENTVALUE", fight, kDebugFightSkill);
                continue;
            }
            const int32_t now = vm.get_int(*hero, "C_NPC.HITCHANCE", uint32_t(fight));
            if (now < kDebugFightSkill) _progression->raise_fight_talent(fight, kDebugFightSkill - now);
        }
        for (const char* name : {"NPC_TALENT_PICKLOCK", "NPC_TALENT_SNEAK", "NPC_TALENT_PICKPOCKET"}) {
            const int32_t thief = constant(name);
            if (thief < 0) continue;
            if (gothic1) {
                setTalent("NPC_SETTALENTSKILL", thief, std::strcmp(name, "NPC_TALENT_SNEAK") == 0 ? 1 : kDebugFightRank);
                setTalent("NPC_SETTALENTVALUE", thief, kDebugFightSkill);
            } else {
                _progression->set_talent(hero, thief, 1);
            }
        }
        if (vm.get_int(*hero, "C_NPC.LP", 0) < kDebugLearnPoints) vm.set_int(*hero, "C_NPC.LP", kDebugLearnPoints);
    }
    [self refreshHeroWeapons];
    [self debugNote:@"Gear"];
}

- (void)setUpFlyButton {
    UIButtonConfiguration* configuration = [UIButtonConfiguration filledButtonConfiguration];
    configuration.title = @"Fly: off";
    configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
    configuration.baseBackgroundColor = [UIColor colorWithWhite:0 alpha:0.45];
    configuration.baseForegroundColor = UIColor.whiteColor;
    configuration.contentInsets = NSDirectionalEdgeInsetsMake(6, 10, 6, 10);
    __weak GameViewController* weakSelf = self;
    __block UIButton* flyButton = nil;
    flyButton = [UIButton buttonWithConfiguration:configuration
                                    primaryAction:[UIAction actionWithHandler:^(UIAction* action) {
                                        GameViewController* strongSelf = weakSelf;
                                        if (!strongSelf) return;
                                        const BOOL flying = !strongSelf->_renderer.heroFlying;
                                        strongSelf->_renderer.heroFlying = flying;
                                        [strongSelf debugNote:flying ? @"Fly on" : @"Fly off"];
                                        UIButtonConfiguration* updated = flyButton.configuration;
                                        updated.title = flying ? @"Fly: on" : @"Fly: off";
                                        updated.baseBackgroundColor =
                                            flying ? [UIColor colorWithRed:0.2 green:0.5 blue:1 alpha:0.8] : [UIColor colorWithWhite:0 alpha:0.45];
                                        flyButton.configuration = updated;
                                    }]];
    flyButton.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:flyButton];
    UILayoutGuide* safeArea = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [flyButton.leadingAnchor constraintEqualToAnchor:safeArea.leadingAnchor constant:12],
        [flyButton.topAnchor constraintEqualToAnchor:safeArea.topAnchor constant:64],
    ]];
}

- (void)setUpCloseButton {
    UIButtonConfiguration* configuration = [UIButtonConfiguration filledButtonConfiguration];
    configuration.image = [UIImage systemImageNamed:@"xmark"
                                  withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:14
                                                                                                    weight:UIImageSymbolWeightSemibold]];
    configuration.cornerStyle = UIButtonConfigurationCornerStyleCapsule;
    configuration.baseBackgroundColor = [UIColor colorWithWhite:0 alpha:0.45];
    configuration.baseForegroundColor = UIColor.whiteColor;
    configuration.contentInsets = NSDirectionalEdgeInsetsMake(10, 10, 10, 10);
    __weak GameViewController* weakSelf = self;
    UIButton* button = [UIButton buttonWithConfiguration:configuration
                                           primaryAction:[UIAction actionWithHandler:^(UIAction* action) {
                                               GameViewController* strongSelf = weakSelf;
                                               if (!strongSelf) return;
                                               [strongSelf->_gameUi openMenu];
                                               if (strongSelf->_gameUi.screenOpen) return;
                                               if (strongSelf->_closeHandler) strongSelf->_closeHandler();
                                           }]];
    button.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:button];
    _closeButton = button;
    UILayoutGuide* safeArea = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [button.trailingAnchor constraintEqualToAnchor:safeArea.trailingAnchor constant:-12],
        [button.topAnchor constraintEqualToAnchor:safeArea.topAnchor constant:12],
    ]];
}

+ (BOOL)startedFromEnvironment {
    for (NSString* key in NSProcessInfo.processInfo.environment) {
        if ([key hasPrefix:@"GP_"]) return YES;
    }
    return NO;
}

- (void)setUpLoadingView {
    [self readRestore];
    NSString* worldName = _restore && !_restore->start.empty() ? @(_restore->world.c_str()) : @"";
    _loadingView = [GameUiLoadingView installInView:self.view
                                      gameDirectory:_gameDirectory
                                              world:worldName
                                           fallback:_loadingImage];
    if (_closeButton) [self.view bringSubviewToFront:_closeButton];
}

- (void)waitForTextures {
    [_loadingView setStage:@"" of:kLoadingWorldSteps total:kLoadingSteps];
    if (!_loadingView) {
        [self hideLoadingViewAfter:0];
        return;
    }
    _textureWait = 0;
    __weak GameViewController* weakSelf = self;
    _textureTimer = [NSTimer scheduledTimerWithTimeInterval:0.1
                                                    repeats:YES
                                                      block:^(NSTimer* timer) {
                                                          GameViewController* strongSelf = weakSelf;
                                                          if (!strongSelf) {
                                                              [timer invalidate];
                                                              return;
                                                          }
                                                          strongSelf->_textureWait += 0.1;
                                                          const float progress = strongSelf->_renderer.textureProgress;
                                                          [strongSelf->_loadingView
                                                              setStage:NSLocalizedString(@"loading.textures", nil)
                                                                    of:kLoadingWorldSteps +
                                                                       NSInteger(progress * (kLoadingSteps - kLoadingWorldSteps))
                                                                 total:kLoadingSteps];
                                                          if (progress < 0.999f && strongSelf->_textureWait < 30) return;
                                                          [timer invalidate];
                                                          strongSelf->_textureTimer = nil;
                                                          [strongSelf hideLoadingViewAfter:0.2];
                                                      }];
}

- (void)hideLoadingViewAfter:(NSTimeInterval)delay {
    [_blackout removeFromSuperview];
    _blackout = nil;
    [_textureTimer invalidate];
    _textureTimer = nil;
    _worldShown = YES;
    WorldRenderer* renderer = _renderer;
    if (_loadVideos.count > 0) {
        NSArray<dispatch_block_t>* videos = _loadVideos;
        _loadVideos = nil;
        renderer.worldHeld = NO;
        for (dispatch_block_t video in videos) video();
    }
    if (_loadingView) {
        [_loadingView dismissAfter:delay
                        completion:^{
                            if (!GameVideo.shared.playing) renderer.worldHeld = NO;
                        }];
    } else if (!GameVideo.shared.playing) {
        renderer.worldHeld = NO;
    }
    _loadingView = nil;
}

- (void)readRestore {
    if (const char* path = std::getenv("GP_LOAD_SAVE"); path && !self.restoreData && !_restore) {
        self.restoreData = [NSData dataWithContentsOfFile:@(path)];
    }
    if (self.restoreData && !_restore) {
        auto state = std::make_shared<gp::GameState>();
        std::string failure;
        const auto* bytes = static_cast<const uint8_t*>(self.restoreData.bytes);
        if (gp::read_game_state(std::span<const uint8_t>(bytes, self.restoreData.length), *state, &failure)) {
            _restore = state;
        } else {
            NSLog(@"GothicPort: save not read: %s", failure.c_str());
        }
    }
}

- (void)loadWorld {
    [self ensureRenderer];
    NSString* requested = NSProcessInfo.processInfo.environment[@"GP_WORLD"];
    NSString* worldName = requested.length > 0 ? requested : (_world.length > 0 ? _world : @"NEWWORLD.ZEN");
    [self readRestore];
    if (_restore && !_restore->world.empty()) worldName = @(_restore->world.c_str());
    _worldFile = worldName;
    _playSeconds = _restore ? _restore->play_seconds : 0;
    _playStamp = CACurrentMediaTime();
    const std::shared_ptr<const gp::GameState> restore = _restore;
    NSString* directory = _gameDirectory;
    NSString* cacheDirectory = _cacheDirectory;
    _statusLabel.text = [NSString stringWithFormat:@"Loading %@ ...", worldName];

    __weak GameViewController* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        auto stage = std::chrono::steady_clock::now();
        std::string timings;
        NSInteger stages = 0;
        auto mark = [&, weakSelf](const char* name) {
            const auto now = std::chrono::steady_clock::now();
            timings += std::string(timings.empty() ? "" : ", ") + name + " " +
                       std::to_string(int(std::chrono::duration<double, std::milli>(now - stage).count()));
            stage = now;
            NSString* text = @(name);
            const NSInteger done = ++stages;
            dispatch_async(dispatch_get_main_queue(), ^{
                GameViewController* strongSelf = weakSelf;
                if (strongSelf) [strongSelf->_loadingView setStage:text of:done total:kLoadingSteps];
            });
        };
        std::vector<std::string> errors;
        std::shared_ptr<gp::Vfs> vfs = shared_vfs(directory, &errors);
        if (!vfs) {
            vfs = std::make_shared<gp::Vfs>();
            if (errors.empty()) errors.push_back("no game archives in " + std::string(directory.UTF8String));
        }
        const size_t archives = vfs->archives().size();

        auto world = std::make_shared<gp::World>();
        std::string error = errors.empty() ? std::string() : errors.front();
        bool loaded = false;
        if (archives > 0) {
            const auto data = vfs->read(worldName.UTF8String);
            if (data.empty()) {
                error = std::string(worldName.UTF8String) + " not found";
            } else {
                loaded = gp::load_world(data, *world, &error);
            }
        }
        mark("world");
        std::shared_ptr<gp::SceneGeometry> scene;
        std::shared_ptr<gp::NpcSimulation> simulation;
        auto actors = std::make_shared<gp::ActorScene>();
        auto effects = std::make_shared<gp::EffectScene>();
        std::shared_ptr<const gp::StaticLight> collision;
        gp::DaedalusVm* scriptVm = nullptr;
        std::shared_ptr<gp::MusicTrackTable> trackTable;
        std::shared_ptr<gp::ItemCatalog> itemCatalog;
        auto mobs = std::make_shared<gp::MobScene>();
        auto triggers = std::make_shared<gp::WorldTriggers>();
        std::shared_ptr<gp::Progression> progression;
        std::vector<size_t> heroActorNpcs;
        __block gp::Inventory* heroBag = nullptr;
        auto journal = std::make_shared<gp::Journal>();
        auto interaction = std::make_shared<gp::Interaction>();
        NSString* lightmapCache = @"";
        uint64_t lightmapKey = 0;
        std::vector<float> settleApplied;
        uint32_t sceneKey = 0;
        __block gp::FocusSetup focus;
        __block gp::FocusSetup focusMelee;
        __block gp::FocusSetup focusRanged;
        __block gp::FocusSetup focusMagic;
        __block bool focusCombat = false;
        if (loaded) {
            gp::Population population;
            std::shared_ptr<gp::DaedalusScript> script;
            std::unique_ptr<gp::DaedalusVm> vm;
            gp::PopulateOptions options;
            options.vfs = vfs;
            const gp::WorldRecord* worldRecord = nullptr;
            if (restore) {
                const auto found = restore->worlds.find(gp::to_upper_ascii(worldName.UTF8String));
                if (found != restore->worlds.end()) worldRecord = &found->second;
                options.startup = worldRecord == nullptr;
                options.world = worldRecord;
                options.globals = &restore->globals;
                options.hero = restore->has_hero ? &restore->hero : nullptr;
                options.hero_start = restore->start;
                options.hero_placed = restore->start.empty();
            }
            run_world_scripts(directory.UTF8String, worldName.UTF8String, population, script, vm, options);
            if (!vm) vm = std::make_unique<gp::DaedalusVm>(*script);
            scriptVm = vm.get();
            gp::read_focus_setup(*vm, "Focus_Normal", focus);
            focusCombat = gp::read_focus_setup(*vm, "Focus_Melee", focusMelee) &&
                          gp::read_focus_setup(*vm, "Focus_Ranged", focusRanged) &&
                          gp::read_focus_setup(*vm, "Focus_Magic", focusMagic);
            mark("scripts");
            itemCatalog = std::make_shared<gp::ItemCatalog>(*vm);
            gp::prepare_world_items(*world, population, *itemCatalog);
            scene = std::make_shared<gp::SceneGeometry>(gp::build_scene(*world, *vfs));
            mark("scene");
            const gp::GraphicsSettings graphics = app_graphics_settings();
            const SceneProcessing processed = process_scene(scene, *world, graphics, worldName, cacheDirectory, mark);
            if (!processed.cache_path.empty()) {
                lightmapCache = @((processed.cache_path.substr(0, processed.cache_path.size() - 6) + ".lightmaps").c_str());
                lightmapKey = processed.cache_key;
            }
            settleApplied = scene->settle.vob_shift;
            sceneKey = scene_processing_key(graphics);
            gp::apply_settle(scene->settle, *world);
            triggers->build(*world, *scene);
            mark("triggers");
            collision = graphics.terrain_smoothing ? std::make_shared<const gp::StaticLight>(world->mesh, scene)
                                                   : std::make_shared<const gp::StaticLight>(world->mesh);
            mark("ground");
            const int minutes = restore ? int(restore->minutes) : start_minutes();
            std::vector<size_t> actor_npcs;
            actors->smooth_meshes = graphics.character_smoothing;
            gp::place_npcs(population, *world, *vfs, minutes, *actors, nullptr, &actor_npcs, collision.get());
            heroActorNpcs = actor_npcs;
            effects->mob_routines = population.mob_routines;
            simulation = std::make_shared<gp::NpcSimulation>(script, std::move(vm), std::move(population),
                                                             std::move(actor_npcs), *world, *vfs, *actors,
                                                             float(minutes), collision);
            mark("npcs");
            {
                gp::Population& live = const_cast<gp::Population&>(simulation->population());
                const size_t heroNpc = live.hero != gp::kNoHero && live.hero < live.npcs.size() ? live.hero : gp::kNoHero;
                const uint32_t heroActor = static_cast<uint32_t>(simulation->hero_actor());
                gp::Inventory* bag = heroNpc != gp::kNoHero ? &live.npcs[heroNpc].inventory : nullptr;
                gp::DaedalusInstance* heroInstance = heroNpc != gp::kNoHero ? live.npcs[heroNpc].script_instance : nullptr;
                if (mobs->build(*world, *vfs)) {
                    mobs->set_actors(*actors, *vfs);
                    mobs->set_script(*scriptVm);
                    if (itemCatalog) mobs->set_catalog(*itemCatalog);
                    mobs->set_ground(collision);
                    mobs->set_user(heroActor, bag, heroInstance);
                    if (heroActor < actors->actors.size()) {
                        mobs->resolve_states(actors->assets[actors->actors[heroActor].asset], *vfs);
                    }
                }
                if (heroInstance && scriptVm) {
                    progression = std::make_shared<gp::Progression>(*scriptVm, heroInstance);
                    progression->install();
                    if (simulation) {
                        std::weak_ptr<gp::Progression> weakPrint = progression;
                        progression->set_queued_ai_print(true);
                        simulation->set_print_hook([weakPrint](const std::string& text, int32_t x, int32_t y,
                                                               const std::string& font, int32_t seconds) {
                            if (const auto live = weakPrint.lock()) live->show_screen_message(text, x, y, font, seconds);
                        });
                        progression->adopt_talents(simulation->population().talents);
                        std::weak_ptr<gp::NpcSimulation> weakTalents = simulation;
                        progression->set_skill_changed([weakTalents](gp::DaedalusInstance* npc, int32_t talent, int32_t from, int32_t to) {
                            if (const auto live = weakTalents.lock()) live->talent_skill_changed(npc, talent, from, to);
                        });
                    }
                    std::weak_ptr<gp::Progression> weakProgression = progression;
                    mobs->set_talent([weakProgression](uint32_t, int32_t talent) -> int32_t {
                        const auto live = weakProgression.lock();
                        return live && talent >= 0 ? live->talent(size_t(talent)) : 0;
                    });
                    mobs->set_talent_value([weakProgression](uint32_t, int32_t talent) -> int32_t {
                        const auto live = weakProgression.lock();
                        return live && talent >= 0 ? live->talent_value(size_t(talent)) : 0;
                    });
                }
                if (scriptVm) journal->install(*scriptVm);
                heroBag = bag;
                if (bag && itemCatalog) give_test_items(*bag, *itemCatalog);
                interaction->set_world(world);
                if (simulation) {
                    std::weak_ptr<gp::NpcSimulation> weakSimulation = simulation;
                    interaction->set_drop_filter([weakSimulation](int32_t item) {
                        const auto live = weakSimulation.lock();
                        return live && live->mod_refuses_drop(item);
                    });
                }
                interaction->set_catalog(itemCatalog.get());
                interaction->set_inventory(bag);
                interaction->set_mobs(mobs.get());
                interaction->set_hero(heroActor);
                mobs->set_routines(simulation->population().mob_routines);
                simulation->set_mob_scene(mobs.get());
                simulation->set_interaction(interaction.get());
                gp::NpcSimulation* perceiver = simulation.get();
                std::weak_ptr<gp::WorldTriggers> takenTriggers = triggers;
                interaction->set_listener([perceiver, takenTriggers](const gp::InteractionEvent& event) {
                    perceiver->hero_took_item(event.item, event.dropped);
                    if (const auto live = takenTriggers.lock()) live->item_left(event.position);
                });
                interaction->set_landing([perceiver](int32_t owner) { perceiver->item_landed(owner); });
                mobs->set_use_perception([perceiver](uint32_t actor, uint32_t mob) { perceiver->mob_used(actor, mob); });
                if (scriptVm) {
                    std::weak_ptr<gp::Interaction> weakInteraction = interaction;
                    scriptVm->register_external("WLD_INSERTITEM", [weakInteraction, perceiver](gp::DaedalusVm& v) {
                        const std::string spawn = v.pop_string();
                        const int32_t item = v.pop_int();
                        const auto live = weakInteraction.lock();
                        gp::Vec3 position;
                        if (live && perceiver->spawn_point(spawn, position)) live->insert_item(item, position);
                    });
                    for (const bool on : {true, false}) {
                        scriptVm->register_external(on ? "WLD_SENDTRIGGER" : "WLD_SENDUNTRIGGER",
                                                    [takenTriggers, on](gp::DaedalusVm& v) {
                                                        const std::string name = v.pop_string();
                                                        if (const auto live = takenTriggers.lock()) live->send_to_vob(name, on);
                                                    });
                    }
                    gp::ScriptWorld scriptWorld;
                    scriptWorld.find_vob = [takenTriggers](const std::string& name) {
                        const auto live = takenTriggers.lock();
                        return live ? live->find_vob(name) : -1;
                    };
                    scriptWorld.mover_state = [takenTriggers](int32_t vob) {
                        const auto live = takenTriggers.lock();
                        return live ? live->mover_state(vob) : -1;
                    };
                    scriptWorld.transform = [takenTriggers](int32_t vob, std::array<float, 12>& trafo) {
                        const auto live = takenTriggers.lock();
                        gp::Transform transform;
                        if (!live || !live->vob_transform(vob, transform)) return false;
                        const auto& m = transform.rotation;
                        trafo = {m[0], m[1], m[2], transform.position.x, m[3], m[4], m[5], transform.position.y,
                                 m[6], m[7], m[8], transform.position.z};
                        return true;
                    };
                    scriptWorld.class_name = [takenTriggers](int32_t vob) {
                        const auto live = takenTriggers.lock();
                        return live ? live->vob_class(vob) : std::string();
                    };
                    scriptVm->libraries().set_world(std::move(scriptWorld));
                    if (scriptVm->libraries().kmlib()) {
                        auto table = std::make_shared<gp::MusicTrackTable>();
                        std::string trackError;
                        if (table->load(*scriptVm, &trackError)) {
                            trackTable = table;
                            scriptVm->libraries().set_music_host([table](const gp::KmMusicCommand& command) {
                                gp::MusicTrack track;
                                std::string error;
                                if (command.override && !table->track(command.track, track, &error)) {
                                    NSLog(@"GothicPort: music override: %s", error.c_str());
                                    return;
                                }
                                const bool override = command.override;
                                dispatch_async(dispatch_get_main_queue(), ^{
                                    if (override) {
                                        [GameAudio.shared overrideMusicTrack:track];
                                    } else {
                                        [GameAudio.shared disableMusicOverride];
                                    }
                                });
                            });
                        } else {
                            NSLog(@"GothicPort: no music tracks: %s", trackError.c_str());
                        }
                    }
                    simulation->set_object_routine_hook([takenTriggers](const std::string& name, bool on) {
                        if (const auto live = takenTriggers.lock()) live->send_routine(name, on);
                    });
                }
            }
            mark("mobs");
            build_world_effects(directory.UTF8String, *world, *vfs, *effects, simulation->population().blood_visuals());
            build_test_actors(*world, *vfs, *actors, *collision);
            mark("effects");
            simulation->set_collision(std::make_shared<const gp::StaticCollision>(scene));
            mobs->set_objects(simulation->objects());
            mark("collision");
            NSLog(@"GothicPort: load ms: %s", timings.c_str());
        }

        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* strongSelf = weakSelf;
            if (!strongSelf) {
                return;
            }
            if (!loaded) {
                strongSelf->_statusLabel.text =
                    [NSString stringWithFormat:@"Cannot load %@ from %@\n%s", worldName, directory, error.c_str()];
                strongSelf->_statusLabel.hidden = NO;
                [strongSelf hideLoadingViewAfter:0];
                return;
            }
            gp::SkySettings sky;
            gp::read_sky_settings(directory.UTF8String, sky);
            [strongSelf->_renderer setSkySettings:sky];
            strongSelf->_renderer.dontSwitchToThirdPerson =
                gp::gothic_ini_bool(directory.UTF8String, "ENGINE", "zDontSwitchToThirdPerson", false);
            gp::CameraSetup camera;
            if (gp::load_camera_setup(directory.UTF8String, "CamModNormal", camera)) {
                camera.velo_trans = gp::mobile_camera_speed("CAMMODNORMAL");
                [strongSelf->_renderer setCameraSetup:camera];
            }
            gp::CameraModes cameraModes;
            if (gp::load_camera_modes(directory.UTF8String, cameraModes)) {
                gp::apply_mobile_camera_speeds(cameraModes);
                [strongSelf->_renderer setCameraModes:cameraModes];
            }
            strongSelf->_renderer.cameraZoom = [NSUserDefaults.standardUserDefaults floatForKey:@"camera_zoom"];
            [strongSelf->_renderer setFocusSetup:focus];
            if (focusCombat) [strongSelf->_renderer setCombatFocusMelee:focusMelee ranged:focusRanged magic:focusMagic];
            strongSelf->_mobs = mobs;
            strongSelf->_progression = progression;
            strongSelf->_sneakTalent = scriptVm && scriptVm->script().index_of("NPC_TALENT_SNEAK") >= 0
                                           ? scriptVm->global_int("NPC_TALENT_SNEAK")
                                           : -1;
            strongSelf->_itemCatalog = itemCatalog;
            strongSelf->_heroBag = heroBag;
            strongSelf->_simulationRef = simulation;
            [strongSelf applyBloodOption];
            [strongSelf->_lockTimer invalidate];
            __weak GameViewController* weakLock = strongSelf;
            strongSelf->_lockTimer = [NSTimer scheduledTimerWithTimeInterval:kLockpickPoll
                                                                     repeats:YES
                                                                       block:^(NSTimer* timer) {
                                                                           GameViewController* owner = weakLock;
                                                                           if (!owner) {
                                                                               [timer invalidate];
                                                                               return;
                                                                           }
                                                                           [owner updateLockpick];
                                                                       }];
            strongSelf->_heroMeleeItem = -2;
            strongSelf->_heroRangedItem = -2;
            strongSelf->_journal = journal;
            strongSelf->_interaction = interaction;
            [strongSelf->_renderer setInteraction:interaction.get()];
            [strongSelf->_renderer setActorNpcs:heroActorNpcs];
            [strongSelf->_renderer setLightmapCache:lightmapCache key:lightmapKey];
            [GameAudio.shared startWithVfs:vfs gameDirectory:directory];
            [GameAudio.shared setWorld:world actors:actors ground:collision simulation:simulation];
            [GameAudio.shared setMusicTracks:trackTable];
            if (simulation && simulation->mod_music_zone_hook()) {
                std::weak_ptr<gp::NpcSimulation> zoneSimulation = simulation;
                [GameAudio.shared setMusicZoneHook:[zoneSimulation](const std::string& theme) {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (const auto live = zoneSimulation.lock()) live->mod_music_zone_changed(theme);
                    });
                }];
            }
            strongSelf->_uiBridge = [[GameUiBridge alloc] initWithGameDirectory:directory
                                                                             vm:scriptVm
                                                                     simulation:simulation];
            strongSelf->_uiBridge.leaveGame = ^{
                GameViewController* inner = weakSelf;
                if (inner && inner.closeHandler) inner.closeHandler();
            };
            strongSelf->_uiBridge.drawWeapon = ^{
                GameViewController* inner = weakSelf;
                if (inner) inner->_renderer.heroDrawMelee = YES;
            };
            strongSelf->_uiBridge.dropItem = ^BOOL(int32_t item) {
                GameViewController* inner = weakSelf;
                if (!inner) return NO;
                BOOL unequippedOnly = NO;
                if (![inner->_renderer dropItem:item unequippedOnly:&unequippedOnly]) return NO;
                if (!unequippedOnly) [inner->_gameUi closeScreen];
                return YES;
            };
            strongSelf->_uiBridge.plunderAgent = ^NSInteger {
                GameViewController* inner = weakSelf;
                return inner ? inner->_renderer.plunderAgent : -1;
            };
            strongSelf->_uiBridge.closePlunder = ^{
                GameViewController* inner = weakSelf;
                if (inner) [inner->_renderer closePlunder];
            };
            strongSelf->_uiBridge.stealEnded = ^(BOOL caught) {
                GameViewController* inner = weakSelf;
                if (inner) [inner->_renderer playHeroAnimation:@"T_STEAL_2_SNEAK"];
            };
            strongSelf->_uiBridge.useItem = ^BOOL(int32_t item) {
                GameViewController* inner = weakSelf;
                if (!inner) return NO;
                if (![inner->_renderer useItem:item]) return NO;
                [inner->_gameUi closeScreen];
                return YES;
            };
            [strongSelf->_uiBridge attachInteraction:interaction.get()];
            strongSelf->_uiBridge.gothic1 = world->bsp_version == gp::kBspVersionGothic1;
            strongSelf->_uiBridge.heroPose = ^BOOL(float* x, float* z, float* yaw, NSString* __autoreleasing* name) {
                GameViewController* inner = weakSelf;
                if (!inner) return NO;
                const gp::ActorScene* scene = [inner->_renderer actorScene];
                const uint32_t hero = [inner heroActorIndex];
                if (!scene || hero >= scene->actors.size()) return NO;
                const gp::Actor& actor = scene->actors[hero];
                *x = actor.transform.position.x;
                *z = actor.transform.position.z;
                *yaw = inner->_renderer.heroYaw * 180.0f / float(M_PI);
                *name = inner->_worldFile.lastPathComponent ?: @"";
                return YES;
            };
            strongSelf->_uiBridge.progression = progression.get();
            if (scriptVm && mobs && simulation) {
                std::weak_ptr<gp::NpcSimulation> weakSimulation = simulation;
                mobs->register_externals(*scriptVm, [weakSimulation](const gp::DaedalusInstance* instance) -> int32_t {
                    const auto live = weakSimulation.lock();
                    return live ? live->actor_of_instance(instance) : -1;
                });
            }
            if (scriptVm) {
                std::weak_ptr<gp::NpcSimulation> blendWorld = simulation;
                const auto playVideo = [weakSelf, blendWorld](const std::string& name, bool screenBlend, bool exitSession) {
                    GameViewController* inner = weakSelf;
                    if (!inner) return;
                    __weak WorldRenderer* renderer = inner->_renderer;
                    __block BOOL held = NO;
                    __block BOOL holding = NO;
                    __block BOOL shown = NO;
                    [GameVideo.shared play:@(name.c_str())
                        screenBlend:screenBlend
                        exitSession:exitSession
                        started:^{
                            GameViewController* owner = weakSelf;
                            shown = owner && owner->_worldShown;
                            held = renderer.worldHeld;
                            holding = YES;
                            renderer.worldHeld = YES;
                            if (screenBlend && !exitSession) {
                                if (const auto live = blendWorld.lock()) live->play_player_effect("BLACK_SCREEN");
                            }
                        }
                        completion:^(BOOL played) {
                            GameViewController* owner = weakSelf;
                            if (holding && !exitSession) {
                                if (shown) {
                                    renderer.worldHeld = held;
                                } else if (owner && owner->_worldShown) {
                                    renderer.worldHeld = NO;
                                }
                            }
                            if (!owner) return;
                            if (exitSession && owner->_exitPending == kExitNone) owner->_exitPending = kExitSession;
                            [owner finishPendingExit];
                        }];
                };
                for (const bool game : {false, true}) {
                    scriptVm->register_external(game ? "EXITGAME" : "EXITSESSION", [weakSelf, game](gp::DaedalusVm&) {
                        GameViewController* owner = weakSelf;
                        if (!owner) return;
                        owner->_exitPending = game ? kExitGame : kExitSession;
                        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(kExitSessionWait * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                            GameViewController* later = weakSelf;
                            if (later && !GameVideo.shared.playing) [later finishPendingExit];
                        });
                    });
                }
                scriptVm->register_external("PLAYVIDEO", [playVideo](gp::DaedalusVm& v) {
                    const std::string name = v.pop_string();
                    playVideo(name, false, false);
                    v.push_int(1);
                });
                scriptVm->register_external("PLAYVIDEOEX", [playVideo](gp::DaedalusVm& v) {
                    const bool exitSession = v.pop_int() != 0;
                    const bool screenBlend = v.pop_int() != 0;
                    const std::string name = v.pop_string();
                    playVideo(name, screenBlend, exitSession);
                    v.push_int(1);
                });
                if (simulation) {
                    for (const gp::LoadVideo& video : simulation->population().videos) {
                        const std::string name = video.name;
                        const bool screenBlend = video.screen_blend;
                        const bool exitSession = video.exit_session;
                        if (strongSelf->_worldShown) {
                            playVideo(name, screenBlend, exitSession);
                            continue;
                        }
                        if (!strongSelf->_loadVideos) strongSelf->_loadVideos = [NSMutableArray array];
                        [strongSelf->_loadVideos addObject:^{
                            playVideo(name, screenBlend, exitSession);
                        }];
                    }
                }
            }
            strongSelf->_uiBridge.journal = journal.get();
            strongSelf->_uiBridge.mobs = mobs.get();
            if (std::getenv("GP_GAPS") && scriptVm) {
                [strongSelf->_uiBridge uiDialogue];
                [strongSelf reportGaps:*scriptVm];
            }
            if (mobs && simulation) {
                std::weak_ptr<gp::MobScene> weakMobs = mobs;
                std::weak_ptr<gp::NpcSimulation> weakWorld = simulation;
                strongSelf->_uiBridge.dialogueClosed = ^(gp::DaedalusInstance*) {
                    const auto liveMobs = weakMobs.lock();
                    const auto liveWorld = weakWorld.lock();
                    if (!liveMobs || !liveWorld) return;
                    const uint32_t hero = static_cast<uint32_t>(liveWorld->hero_actor());
                    const gp::MobUse* use = liveMobs->use_of(hero);
                    if (!use || use->leaving || use->target == gp::kMobLeave || use->production != 0) return;
                    liveMobs->step(hero, -1);
                };
            }
            [strongSelf->_uiBridge startTicking];
            strongSelf->_uiBridge.day = 1;
            strongSelf->_gameUi.source = strongSelf->_uiBridge;
            strongSelf->_uiBridge.saveInfo = ^GameUiSaveInfo*(NSInteger slot) { return [weakSelf uiSaveInfo:slot]; };
            strongSelf->_uiBridge.loadSlot = ^(NSInteger slot) { [weakSelf uiLoadSlot:slot]; };
            strongSelf->_uiBridge.saveSlot = ^BOOL(NSInteger slot) { return [weakSelf uiSaveSlot:slot]; };
            strongSelf->_uiBridge.saveTitledSlot = ^BOOL(NSInteger slot, NSString* title) {
                return [weakSelf uiSaveSlot:slot title:title];
            };
            strongSelf->_uiBridge.saveAllowed = ^BOOL { return [weakSelf saveAllowed]; };
            strongSelf->_uiBridge.spellKey = ^(NSInteger key) { [weakSelf spellKey:key]; };
            strongSelf->_uiBridge.deleteSlot = ^(NSInteger slot) { [weakSelf uiDeleteSlot:slot]; };
            [strongSelf applyRestore];
            if (const char* after = std::getenv("GP_SAVE_AFTER")) {
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(std::atof(after) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    GameViewController* owner = weakSelf;
                    if (!owner) return;
                    const BOOL saved = [owner uiSaveSlot:0];
                    NSLog(@"GothicPort: quick save %@ to %@", saved ? @"written" : @"refused", [owner savePath:0 extension:@"gpsave"]);
                });
            }
            static NSInteger levelChanges = 0;
            NSArray<NSString*>* changes = [NSProcessInfo.processInfo.environment[@"GP_CHANGE_LEVEL"] componentsSeparatedByString:@","];
            if (levelChanges < NSInteger(changes.count) && changes[levelChanges].length > 0) {
                NSArray<NSString*>* parts = [changes[levelChanges] componentsSeparatedByString:@" "];
                ++levelChanges;
                NSString* level = parts.firstObject;
                NSString* start = parts.count > 1 ? parts[1] : @"";
                const char* wait = std::getenv("GP_CHANGE_AFTER");
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t((wait ? std::atof(wait) : 10.0) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    NSLog(@"GothicPort: debug level change to %@ %@", level, start);
                    [weakSelf requestLevelChange:level start:start];
                });
            }
            [GameAudio.shared attachDialogue:[strongSelf->_uiBridge uiDialogue]];
            if (simulation) {
                simulation->set_dialogue_partner([weakSelf]() -> gp::DaedalusInstance* {
                    GameViewController* inner = weakSelf;
                    gp::UiDialogueSession* session = inner ? [inner->_uiBridge uiDialogue] : nullptr;
                    return session && session->active() ? session->partner_instance() : nullptr;
                });
                simulation->set_close_screens([weakSelf]() {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        GameViewController* inner = weakSelf;
                        if (inner) [inner->_gameUi closeInventoryScreens];
                    });
                });
            }
            GameAudio.shared.barkHandler = ^(int32_t speaker, int32_t listener, NSString* text, float seconds) {
                GameViewController* inner = weakSelf;
                if (inner) [inner showBarkFrom:speaker to:listener text:text seconds:seconds];
            };
            void (^dialogueChanged)(void) = ^{
                GameViewController* inner = weakSelf;
                if (!inner) return;
                gp::UiDialogueSession* session = [inner->_uiBridge uiDialogue];
                if (session && session->active()) {
                    [inner->_gameUi openDialogue];
                } else {
                    [inner->_gameUi closeScreen];
                }
            };
            GameAudio.shared.speechLineChanged = dialogueChanged;
            strongSelf->_uiBridge.dialogueChanged = dialogueChanged;
            strongSelf->_uiBridge.frameHandler = ^{
                GameViewController* owner = weakSelf;
                if (!owner) return;
                [owner pollChapter];
                [owner->_gameUi refreshStackedPrints];
                [owner->_gameUi refreshScriptViews];
            };
            if (simulation && progression) {
                for (const gp::LoadChapter& chapter : simulation->population().chapters) {
                    progression->introduce_chapter(
                        gp::ChapterIntro{chapter.title, chapter.subtitle, chapter.texture, chapter.sound, chapter.wait_ms});
                }
            }
            [strongSelf->_gameUi refresh];
            if (const char* partner = std::getenv("GP_TRADE")) {
                if ([strongSelf->_uiBridge openTradeWith:@(partner)]) [strongSelf->_gameUi openDialogue];
            }
            if (std::getenv("GP_DEATH")) {
                [strongSelf->_gameUi openDeath];
                [strongSelf showDeathText];
            }
            if (const char* partner = std::getenv("GP_TALK")) {
                gp::UiDialogueSession* session = [strongSelf->_uiBridge uiDialogue];
                const int32_t symbol =
                    scriptVm ? scriptVm->script().index_of(@(partner).uppercaseString.UTF8String) : -1;
                gp::DaedalusInstance* npc = symbol >= 0 ? scriptVm->instance_of(uint32_t(symbol)) : nullptr;
                if (session && npc && !session->active() && session->start(npc, "")) {
                    [strongSelf->_gameUi openDialogue];
                }
            }
            strongSelf->_renderer.worldHeld = strongSelf->_loadingView != nil;
            if (world->bsp_version != gp::kBspVersionGothic1) {
                [strongSelf->_renderer setEffect:6 off:YES];
                [strongSelf->_renderer setEffect:7 off:YES];
            }
            if ([NSUserDefaults.standardUserDefaults boolForKey:@"debug_mode"]) {
                if (gp::UiDialogueSession* session = [strongSelf->_uiBridge uiDialogue]) session->set_disabled(true);
                if (simulation) simulation->set_hero_ignored(true);
                [strongSelf setGodMode:YES];
                [strongSelf setUpFlyButton];
                [strongSelf setUpEffectToggles];
            }
            [strongSelf->_renderer setWorld:world
                                      scene:scene
                                     actors:actors
                                 simulation:simulation
                                    effects:effects
                                  collision:collision
                                        vfs:vfs
                                       name:worldName];
            if (strongSelf->_restore && strongSelf->_restore->start.empty()) [strongSelf->_renderer restoreSky:strongSelf->_restore->sky];
            [strongSelf wireTriggers:triggers simulation:simulation mobs:mobs actors:actors];
            strongSelf->_sceneWorld = scene ? world : nullptr;
            strongSelf->_sceneVfs = vfs;
            strongSelf->_sceneData = scene;
            strongSelf->_settleApplied = settleApplied;
            strongSelf->_sceneKey = sceneKey;
            strongSelf->_sceneWorldName = worldName;
            [strongSelf rebuildSceneIfNeeded];
            strongSelf->_controls.hidden = !strongSelf->_renderer.heroMode || strongSelf->_gameUi.screenOpen;
            if (strongSelf->_renderer.heroMode) {
                [strongSelf->_closeButton removeFromSuperview];
                strongSelf->_closeButton = nil;
            }
            [strongSelf waitForTextures];
        });
    });
}

- (void)wireTriggers:(std::shared_ptr<gp::WorldTriggers>)triggers
          simulation:(std::shared_ptr<gp::NpcSimulation>)simulation
                mobs:(std::shared_ptr<gp::MobScene>)mobs
              actors:(std::shared_ptr<gp::ActorScene>)actors {
    _triggers = triggers;
    std::weak_ptr<gp::NpcSimulation> weakSimulation = simulation;
    __weak WorldRenderer* weakRenderer = _renderer;
    if (triggers && simulation && simulation->mod_camera_hooks()) {
        triggers->set_camera_hook([weakSimulation](int32_t vob, bool on) {
            if (const auto live = weakSimulation.lock()) live->mod_camera_trigger(vob, on);
        });
    }
    __weak GameViewController* weakSelf = self;
    gp::TriggerHooks hooks;
    hooks.call_script = [weakSimulation](const std::string& function, int32_t actor) {
        if (const auto live = weakSimulation.lock()) live->call_trigger_script(function, actor);
    };
    hooks.damage = [weakSimulation](int32_t actor, float damage, uint32_t mask) {
        if (const auto live = weakSimulation.lock()) live->touch_damage(actor, damage, mask);
    };
    hooks.play_sound = [](const std::string& sound, const gp::Vec3& p) -> uint32_t {
        return [GameAudio.shared startSound:@(sound.c_str()) at:simd_make_float3(p.x, p.y, p.z)];
    };
    hooks.stop_sound = [](uint32_t voice) { [GameAudio.shared stopSound:voice]; };
    hooks.tremor = [weakRenderer](const gp::Vec3& p, float radiusSquared, float milliseconds, const gp::Vec3& amplitude) {
        [weakRenderer addTremorAt:simd_make_float3(p.x, p.y, p.z)
                    radiusSquared:radiusSquared
                     milliseconds:milliseconds
                        amplitude:simd_make_float3(amplitude.x, amplitude.y, amplitude.z)];
    };
    hooks.change_level = [weakSelf, weakSimulation](const std::string& level, const std::string& start) {
        if (auto sim = weakSimulation.lock(); sim && sim->transformed()) {
            sim->end_transform();
            return;
        }
        GameViewController* owner = weakSelf;
        if (owner) [owner requestLevelChange:@(level.c_str()) start:@(start.c_str())];
    };
    hooks.other = [weakRenderer](int32_t vob, bool on) {
        [GameAudio.shared triggerSoundVob:vob on:on];
        [weakRenderer triggerEffectVob:vob on:on];
    };
    std::weak_ptr<gp::MobScene> weakMobs = mobs;
    hooks.mob = [weakMobs](int32_t vob, bool on, const gp::TriggerCause&) {
        if (const auto live = weakMobs.lock()) live->fire_trigger(size_t(vob), on);
    };
    hooks.blocked = [weakSimulation](const gp::Vec3& from, const gp::Vec3& to) {
        const auto live = weakSimulation.lock();
        return live && live->segment_blocked(from, to);
    };
    hooks.trace = [weakSimulation](const gp::Vec3& from, const gp::Vec3& to, gp::Vec3& hit) {
        const auto live = weakSimulation.lock();
        return live && live->segment_trace(from, to, hit);
    };
    triggers->set_hooks(std::move(hooks));
    triggers->set_actors(actors.get(), simulation ? int32_t(simulation->hero_actor()) : -1);
    std::weak_ptr<gp::WorldTriggers> weakTriggers = triggers;
    if (simulation) {
        simulation->set_projectile_hook([weakTriggers](const gp::Vec3& from, const gp::Vec3& to, uint32_t) {
            if (const auto live = weakTriggers.lock()) live->projectile(from, to);
        });
        simulation->set_vob_damage_hook([weakTriggers](uint32_t vob, float damage, uint32_t types, uint32_t actor) {
            if (const auto live = weakTriggers.lock()) live->damage(int32_t(vob), damage, types, actor == UINT32_MAX ? -1 : int32_t(actor));
        });
    }
    mobs->set_trigger([weakTriggers](size_t vob, const std::string&, bool on, int32_t actor) {
        if (const auto live = weakTriggers.lock()) live->mob_changed(int32_t(vob), on ? 0 : 1, on ? 1 : 0, actor);
    });
    [_renderer setTriggers:triggers];
    if (_restore) {
        const auto found = _restore->worlds.find(gp::to_upper_ascii(_worldFile.UTF8String));
        if (found != _restore->worlds.end()) triggers->restore(found->second.triggers);
    }
    triggers->start_world();
}

- (const gp::WorldRecord*)restoredWorld {
    if (!_restore || !_worldFile) return nullptr;
    const auto found = _restore->worlds.find(gp::to_upper_ascii(_worldFile.UTF8String));
    return found == _restore->worlds.end() ? nullptr : &found->second;
}

- (void)applyRestore {
    if (!_restore || !_simulationRef) return;
    const gp::GameState& state = *_restore;
    gp::NpcSimulation& simulation = *_simulationRef;
    simulation.restore_clock(state.day, state.minutes);
    [_gameUi setQuickSlots:state.quick_slots];
    if (state.attitude_size > 0 && state.attitudes.size() == size_t(state.attitude_size) * state.attitude_size) {
        gp::AttitudeTable& table = simulation.attitude_table();
        const int32_t size = std::min<int32_t>(int32_t(state.attitude_size), table.guilds());
        for (int32_t a = 0; a < size; ++a) {
            for (int32_t b = 0; b < size; ++b) table.set(a, b, state.attitudes[size_t(a) * state.attitude_size + size_t(b)]);
        }
    }
    if (_journal) {
        std::vector<gp::JournalTopic> topics;
        for (const gp::JournalRecordTopic& record : state.journal) {
            gp::JournalTopic topic;
            topic.name = record.name;
            topic.mission = record.mission;
            topic.status = gp::JournalStatus(std::min<uint8_t>(record.status, 4));
            for (const gp::JournalRecordEntry& e : record.entries) {
                topic.entries.push_back(gp::JournalEntry{e.text, e.day, e.hour, e.minute});
            }
            topics.push_back(std::move(topic));
        }
        _journal->restore(std::move(topics));
    }
    if (gp::UiDialogueSession* dialogue = [_uiBridge uiDialogue]) {
        std::unordered_set<int32_t> known;
        const gp::DaedalusScript& script = simulation.vm().script();
        for (const std::string& name : state.known_infos) {
            const int32_t symbol = script.index_of(name);
            if (symbol >= 0) known.insert(symbol);
        }
        dialogue->dialogue().restore_known(std::move(known));
    }
    const gp::WorldRecord* world = [self restoredWorld];
    if (!world) return;
    const gp::Population& population = simulation.population();
    for (size_t i = 0; i < world->npcs.size() && i < population.npcs.size(); ++i) {
        const int32_t actor = simulation.actor_of_instance(population.npcs[i].script_instance);
        if (actor < 0) continue;
        if (world->npcs[i].dead) simulation.restore_dead(uint32_t(actor));
        simulation.restore_ai(uint32_t(actor), world->npcs[i], !state.start.empty());
    }
    if (_interaction) {
        _interaction->restore_taken(world->taken);
        for (const gp::DroppedRecord& dropped : world->dropped) {
            for (int32_t n = 0; n < std::max(dropped.amount, 1); ++n) _interaction->insert_item(dropped.item, dropped.position);
        }
    }
    if (_mobs) {
        auto& mobs = _mobs->mobs();
        for (const gp::MobRecord& record : world->mobs) {
            for (size_t m = 0; m < mobs.size(); ++m) {
                if (mobs[m].vob != record.vob) continue;
                _mobs->set_state(uint32_t(m), record.state);
                mobs[m].locked = record.locked;
                mobs[m].destroyed = record.destroyed;
                mobs[m].contents.clear();
                for (const gp::InventoryStack& stack : record.contents) mobs[m].contents.add(stack.item, stack.count);
                break;
            }
        }
    }
}

- (std::shared_ptr<gp::GameState>)captureState {
    if (!_simulationRef) return nullptr;
    auto state = std::make_shared<gp::GameState>();
    if (_restore) state->worlds = _restore->worlds;
    gp::NpcSimulation& simulation = *_simulationRef;
    const std::string worldName = gp::to_upper_ascii(_worldFile.UTF8String);
    state->world = worldName;
    state->day = simulation.day();
    state->minutes = simulation.minutes_of_day();
    state->play_seconds = float(_playSeconds + (CACurrentMediaTime() - _playStamp));
    state->quick_slots = [_gameUi quickSlots];
    if (_renderer) state->sky = [_renderer skyRecord];
    state->globals = gp::capture_int_globals(simulation.vm());
    if (gp::UiDialogueSession* dialogue = [_uiBridge uiDialogue]) {
        const gp::DaedalusScript& script = simulation.vm().script();
        for (int32_t symbol : dialogue->dialogue().known_infos()) {
            if (symbol >= 0 && size_t(symbol) < script.symbols.size()) state->known_infos.push_back(script.symbols[size_t(symbol)].name);
        }
    }
    if (_journal) {
        for (const gp::JournalTopic& topic : _journal->topics()) {
            gp::JournalRecordTopic record;
            record.name = topic.name;
            record.mission = topic.mission;
            record.status = uint8_t(topic.status);
            for (const gp::JournalEntry& e : topic.entries) record.entries.push_back(gp::JournalRecordEntry{e.text, e.day, e.hour, e.minute});
            state->journal.push_back(std::move(record));
        }
    }
    const gp::AttitudeTable& table = simulation.attitude_table();
    state->attitude_size = uint32_t(std::max(table.guilds(), 0));
    for (int32_t a = 0; a < table.guilds(); ++a) {
        for (int32_t b = 0; b < table.guilds(); ++b) state->attitudes.push_back(table.get(a, b));
    }
    const gp::Population& population = simulation.population();
    const gp::ActorScene* scene = [_renderer actorScene];
    auto record_of = [&](const gp::Npc& npc) {
        gp::NpcRecord record = gp::capture_npc(npc);
        record.forward = gp::Vec3{0, 0, 0};
        const int32_t actor = simulation.actor_of_instance(npc.script_instance);
        if (scene && actor >= 0 && size_t(actor) < scene->actors.size()) {
            const gp::Actor& a = scene->actors[size_t(actor)];
            record.position = a.transform.position;
            record.forward = gp::Vec3{a.transform.rotation[2], 0, a.transform.rotation[8]};
            record.dead = simulation.actor_dead(uint32_t(actor));
            simulation.capture_ai(uint32_t(actor), record);
        }
        if (_progression) {
            std::array<int32_t, gp::kTalents> skills{};
            std::array<int32_t, gp::kTalents> values{};
            if (_progression->talents_of_npc(npc.script_instance, skills, values)) {
                for (size_t t = 0; t < gp::kSavedTalents && t < gp::kTalents; ++t) {
                    record.skills[t] = skills[t];
                    record.values[t] = values[t];
                }
            }
        }
        return record;
    };
    gp::WorldRecord world;
    world.world = worldName;
    for (size_t i = 0; i < population.npcs.size(); ++i) {
        if (i == population.hero) continue;
        world.npcs.push_back(record_of(population.npcs[i]));
    }
    if (population.hero < population.npcs.size()) {
        state->hero = record_of(population.npcs[population.hero]);
        state->has_hero = true;
    }
    if (_interaction) {
        world.taken = _interaction->taken_vobs();
        const int32_t burningTorch = simulation.vm().script().index_of("ITLSTORCHBURNING");
        for (const gp::DroppedItem& dropped : _interaction->dropped()) {
            if (_changingLevel && burningTorch >= 0 && dropped.item == burningTorch) continue;
            world.dropped.push_back(gp::DroppedRecord{dropped.item, dropped.amount, dropped.position});
        }
    }
    if (_mobs) {
        for (const gp::Mob& mob : _mobs->mobs()) {
            gp::MobRecord record;
            record.vob = uint32_t(mob.vob);
            record.state = mob.state;
            record.locked = mob.locked;
            record.destroyed = mob.destroyed;
            record.contents = mob.contents.stacks();
            world.mobs.push_back(std::move(record));
        }
    }
    if (_triggers) world.triggers = _triggers->capture();
    state->worlds[worldName] = std::move(world);
    return state;
}

- (NSString*)savesDirectory {
    NSString* base = _cacheDirectory.length > 0 ? [_cacheDirectory stringByDeletingLastPathComponent]
                                                : NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString* path = [base stringByAppendingPathComponent:@"Saves"];
    [NSFileManager.defaultManager createDirectoryAtPath:path withIntermediateDirectories:YES attributes:nil error:nil];
    return path;
}

- (NSString*)savePath:(NSInteger)slot extension:(NSString*)extension {
    NSString* name = slot == 0 ? @"quicksave" : [NSString stringWithFormat:@"savegame%ld", long(slot)];
    return [[self.savesDirectory stringByAppendingPathComponent:name] stringByAppendingPathExtension:extension];
}

- (void)spellKey:(NSInteger)key {
    if (!_simulationRef || !_renderer.heroMode || _gameUi.dialogueOpen) return;
    if (_interaction && _interaction->busy()) return;
    gp::NpcSimulation& simulation = *_simulationRef;
    if (_renderer.heroMagic) {
        if (simulation.hero_spell_key() == int(key)) {
            _renderer.heroDrawMagic = YES;
        } else if (simulation.select_hero_spell_key(int(key)) && _progression) {
            _progression->show_message(simulation.hero_spell_name(), kSpellNameSeconds);
        }
        return;
    }
    if (!simulation.select_hero_spell_key(int(key))) return;
    if (_progression) _progression->show_message(simulation.hero_spell_name(), kSpellNameSeconds);
    _renderer.heroDrawMagic = YES;
}

- (void)pauseForBackground {
    if (!_worldShown || _gameUi.pausesWorld || ![self menuAllowed]) return;
    [_gameUi openMenu];
}

- (BOOL)menuAllowed {
    if (!_simulationRef || !_renderer.heroMode) return YES;
    if (GameVideo.shared.playing) return NO;
    const int32_t body = _simulationRef->hero_body_state() & 0x7f;
    if (body == 10 || body == 13 || body == 20 || _renderer.heroFalling) return NO;
    if (_gameUi.dialogueOpen) return NO;
    if (_uiBridge.uiStealOpen || _renderer.plunderAgent >= 0) return NO;
    if (_simulationRef->mod_camera_lock()) return NO;
    return YES;
}

- (BOOL)saveAllowed {
    if (_savingView) return NO;
    if (!_simulationRef || !_renderer.heroMode || _renderer.heroDead) return NO;
    if (![self menuAllowed]) return NO;
    if (_simulationRef->mod_save_disabled()) return NO;
    const int32_t state = _simulationRef->hero_body_state();
    const int32_t body = state & 0x7f;
    if (body == 11 || body == 12 || (body >= 14 && body <= 18) || body == 28) return NO;
    if ((state & (0x800 | 0x1000 | 0x2000)) != 0 || _simulationRef->transformed()) return NO;
    if (_interaction && (_interaction->busy() || _interaction->using_item())) return NO;
    if (_renderer.heroMagic && _renderer.heroAttack) return NO;
    return YES;
}

- (BOOL)saveCompatible:(NSInteger)slot {
    if (!_simulationRef) return YES;
    const gp::ScriptLibraries& libraries = _simulationRef->vm().libraries();
    if (!libraries.kmlib_menu()) return YES;
    NSDictionary* info = [NSDictionary dictionaryWithContentsOfFile:[self savePath:slot extension:@"plist"]];
    const int version = [info[@"version"] isKindOfClass:NSString.class] ? std::atoi([info[@"version"] UTF8String]) : 0;
    if (version <= 0 || version == libraries.kmlib_save_version()) return YES;
    const gp::DaedalusScript& script = _simulationRef->vm().script();
    const int32_t symbol = script.index_of("ERROR_SAVE_NOTCOMPATIBLE");
    if (symbol >= 0 && !script.symbols[size_t(symbol)].strings.empty()) [_gameUi showMenuInformation:script.symbols[size_t(symbol)].strings[0]];
    return NO;
}

- (GameUiSaveInfo*)uiSaveInfo:(NSInteger)slot {
    NSDictionary* info = [NSDictionary dictionaryWithContentsOfFile:[self savePath:slot extension:@"plist"]];
    if (!info) return nil;
    GameUiSaveInfo* result = [[GameUiSaveInfo alloc] init];
    result.title = info[@"title"];
    result.world = info[@"world"];
    result.saved = info[@"saved"];
    result.gameTime = [NSString stringWithFormat:@"%@ - %d:%02d", info[@"day"], [info[@"hour"] intValue], [info[@"minute"] intValue]];
    const int seconds = [info[@"play"] intValue];
    result.playTime = [NSString stringWithFormat:@"%d h %d min", seconds / 3600, (seconds / 60) % 60];
    result.thumbnail = [UIImage imageWithContentsOfFile:[self savePath:slot extension:@"jpg"]];
    return result;
}

- (BOOL)uiSaveSlot:(NSInteger)slot {
    return [self uiSaveSlot:slot title:nil];
}

- (BOOL)uiSaveSlot:(NSInteger)slot title:(NSString*)title {
    if (![self saveAllowed]) return NO;
    const std::shared_ptr<gp::GameState> state = [self captureState];
    if (!state) return NO;
    NSDateFormatter* formatter = [[NSDateFormatter alloc] init];
    formatter.dateFormat = @"dd.MM.yyyy - HH:mm";
    NSString* saved = [formatter stringFromDate:NSDate.date];
    NSDateFormatter* titleFormatter = [[NSDateFormatter alloc] init];
    titleFormatter.dateFormat = @"yyyy_MM_dd_HH:mm";
    NSString* file = [@(state->world.c_str()) stringByDeletingPathExtension].uppercaseString;
    NSString* world = file;
    if (_simulationRef) {
        const std::string level = "LEVELNAME_" + std::string(file.UTF8String);
        const gp::DaedalusScript& script = _simulationRef->vm().script();
        const int32_t symbol = script.index_of(level);
        if (symbol >= 0 && !script.symbols[size_t(symbol)].strings.empty() && !script.symbols[size_t(symbol)].strings[0].empty()) {
            world = @(gp::decode_text(script.symbols[size_t(symbol)].strings[0]).c_str()) ?: file;
        }
    }
    const int minutes = int(state->minutes);
    state->title = title.length ? title.UTF8String
                                : [NSString stringWithFormat:@"%@_%@", file, [titleFormatter stringFromDate:NSDate.date]].UTF8String;
    state->saved = saved.UTF8String;
    NSMutableDictionary* info = [@{
        @"title" : @(state->title.c_str()),
        @"world" : world,
        @"saved" : saved,
        @"day" : @(state->day + 1),
        @"hour" : @(minutes / 60),
        @"minute" : @(minutes % 60),
        @"play" : @(int(state->play_seconds)),
    } mutableCopy];
    if (_simulationRef && _simulationRef->vm().libraries().kmlib_menu()) {
        info[@"version"] = [NSString stringWithFormat:@"%d", _simulationRef->vm().libraries().kmlib_save_version()];
    }
    NSString* statePath = [self savePath:slot extension:@"gpsave"];
    NSString* infoPath = [self savePath:slot extension:@"plist"];
    GameUiLoadingView* overlay = [GameUiLoadingView installSavingInView:self.view gameDirectory:_gameDirectory world:_world];
    _savingView = overlay;
    const BOOL heldBefore = _renderer.worldHeld;
    _renderer.worldHeld = YES;
    const CFTimeInterval started = CACurrentMediaTime();
    __block float stage = kSaveCaptured;
    __block BOOL finished = NO;
    overlay.progress = 0;
    __weak GameViewController* weakSelf = self;
    [NSTimer scheduledTimerWithTimeInterval:kSaveTick
                                    repeats:YES
                                      block:^(NSTimer* timer) {
                                          const double elapsed = CACurrentMediaTime() - started;
                                          const float paced = float(std::min(1.0, elapsed / kSaveMinimum));
                                          overlay.progress = std::min(stage, paced);
                                          if (!finished || elapsed < kSaveMinimum) return;
                                          [timer invalidate];
                                          [overlay dismissAfter:0
                                                     completion:^{
                                                         GameViewController* owner = weakSelf;
                                                         if (!owner || owner->_savingView != overlay) return;
                                                         owner->_savingView = nil;
                                                         owner->_renderer.worldHeld = heldBefore;
                                                         [owner->_gameUi refresh];
                                                     }];
                                      }];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::vector<uint8_t> bytes;
        gp::write_game_state(*state, bytes);
        dispatch_async(dispatch_get_main_queue(), ^{
            stage = kSaveEncoded;
        });
        NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
        const BOOL written = [data writeToFile:statePath atomically:YES];
        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* strongSelf = weakSelf;
            if (written) [info writeToFile:infoPath atomically:YES];
            if (written && strongSelf) [strongSelf writeThumbnail:slot];
            if (!written) NSLog(@"GothicPort: save not written to %@", statePath);
            stage = kSaveWritten;
            finished = YES;
        });
    });
    return YES;
}

- (void)uiLoadSlot:(NSInteger)slot {
    if (_worldStarted && _simulationRef && _simulationRef->mod_load_disabled()) return;
    if (![self saveCompatible:slot]) return;
    NSData* data = [NSData dataWithContentsOfFile:[self savePath:slot extension:@"gpsave"]];
    if (!data) return;
    if (!_worldStarted) {
        self.restoreData = data;
        _restore = nullptr;
        _worldStarted = YES;
        [_gameUi closeScreen];
        if (!_loadingView) [self setUpLoadingView];
        __weak GameViewController* weakSelf = self;
        dispatch_async(dispatch_get_main_queue(), ^{
            [weakSelf loadWorld];
        });
        return;
    }
    if (self.restartHandler) self.restartHandler(data);
}

- (void)takeThumbnail:(MTKView*)view {
    if (!_renderer || !_worldShown || !view) return;
    const BOOL framebufferOnly = view.framebufferOnly;
    view.framebufferOnly = NO;
    __weak GameViewController* weakSelf = self;
    __weak MTKView* weakView = view;
    [_renderer snapshotNextFrame:^(UIImage* image) {
        GameViewController* owner = weakSelf;
        if (owner) owner->_thumbnail = image;
        weakView.framebufferOnly = framebufferOnly;
    }];
    [view draw];
}

- (void)writeThumbnail:(NSInteger)slot {
    NSString* path = [self savePath:slot extension:@"jpg"];
    MTKView* view = (MTKView*)self.view;
    if (view.paused || !view) {
        NSData* data = UIImageJPEGRepresentation(_thumbnail, kThumbnailQuality);
        if (data) {
            [data writeToFile:path atomically:YES];
        } else {
            [NSFileManager.defaultManager removeItemAtPath:path error:nil];
        }
        return;
    }
    const BOOL framebufferOnly = view.framebufferOnly;
    view.framebufferOnly = NO;
    __weak MTKView* weakView = view;
    [_renderer snapshotNextFrame:^(UIImage* image) {
        weakView.framebufferOnly = framebufferOnly;
        NSData* data = UIImageJPEGRepresentation(image, kThumbnailQuality);
        if (data) [data writeToFile:path atomically:YES];
    }];
}

- (void)uiDeleteSlot:(NSInteger)slot {
    [NSFileManager.defaultManager removeItemAtPath:[self savePath:slot extension:@"gpsave"] error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[self savePath:slot extension:@"plist"] error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[self savePath:slot extension:@"jpg"] error:nil];
}

- (void)requestLevelChange:(NSString*)level start:(NSString*)start {
    if (_changingLevel || !self.restartHandler) return;
    _changingLevel = YES;
    __weak GameViewController* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        GameViewController* owner = weakSelf;
        if (!owner) return;
        const std::shared_ptr<gp::GameState> state = [owner captureState];
        if (!state) {
            owner->_changingLevel = NO;
            return;
        }
        NSString* file = [level stringByReplacingOccurrencesOfString:@"\\" withString:@"/"].lastPathComponent;
        state->world = gp::to_upper_ascii(file.UTF8String);
        state->start = gp::to_upper_ascii(start.UTF8String);
        std::vector<uint8_t> bytes;
        gp::write_game_state(*state, bytes);
        owner.restartHandler([NSData dataWithBytes:bytes.data() length:bytes.size()]);
    });
}

- (float)videoOption:(NSString*)key {
    NSString* stored = game_option(_gameDirectory, "VIDEO", key.UTF8String);
    if (stored) return [stored floatValue];
    std::string value;
    if (_gameDirectory && gp::gothic_ini_value(_gameDirectory.UTF8String, "VIDEO", key.UTF8String, value)) {
        return float(std::atof(value.c_str()));
    }
    return 0.5f;
}

- (void)applyPictureSettings {
    [_renderer setPictureGamma:[self videoOption:@"zVidGamma"]
                      contrast:[self videoOption:@"zVidContrast"]
                    brightness:[self videoOption:@"zVidBrightness"]];
}

- (void)weaponKeyDown {
    [self stopWeaponKey];
    _weaponKeyStart = CACurrentMediaTime();
    _weaponKeyLong = NO;
    _weaponKeyMagic = NO;
    if (_renderer.heroMonster) {
        _renderer.heroDrawMelee = YES;
        return;
    }
    const BOOL standing = _renderer.heroStanding;
    if (!standing && !_renderer.heroRunning) return;
    if (_renderer.heroArmed) {
        [_renderer holsterHero];
        return;
    }
    if (!standing) {
        [self drawLastWeapon];
        return;
    }
    _weaponKeyLink = [CADisplayLink displayLinkWithTarget:self selector:@selector(weaponKeyTick:)];
    [_weaponKeyLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)weaponKeyTick:(CADisplayLink*)link {
    if (CACurrentMediaTime() - _weaponKeyStart > kWeaponLongPress) _weaponKeyLong = YES;
    if (!_weaponKeyLong || _weaponKeyMagic || !_renderer.heroStanding || _renderer.heroArmed) return;
    _weaponKeyMagic = YES;
    _renderer.heroDrawMagic = YES;
}

- (void)weaponKeyUp {
    const BOOL tracked = _weaponKeyLink != nil;
    [self stopWeaponKey];
    if (!tracked || _weaponKeyLong) return;
    if (_renderer.heroStanding && !_renderer.heroArmed) [self drawLastWeapon];
}

- (void)stopWeaponKey {
    [_weaponKeyLink invalidate];
    _weaponKeyLink = nil;
}

- (void)drawLastWeapon {
    if (_lastWeaponSlot == 2) {
        _renderer.heroDrawMagic = YES;
    } else if (_lastWeaponSlot == 1 && _heroRangedItem >= 0) {
        _renderer.heroDrawRanged = YES;
    } else {
        _renderer.heroDrawMelee = YES;
    }
}

- (void)openMap {
    if (_renderer.gothic1) {
        [_gameUi openMap];
        return;
    }
    if (!_simulationRef || !_itemCatalog || !_heroBag) return;
    gp::DaedalusVm& vm = _simulationRef->vm();
    const int32_t function = vm.script().index_of("PLAYER_HOTKEY_SCREEN_MAP");
    int32_t item = -1;
    if (function >= 0 && vm.script().symbols[size_t(function)].type == gp::DaedalusType::Function) {
        const gp::Population& population = _simulationRef->population();
        gp::DaedalusInstance* hero =
            population.hero < population.npcs.size() ? population.npcs[population.hero].script_instance : nullptr;
        gp::DaedalusInstance* saved = vm.global_instance("SELF");
        vm.set_global_instance("SELF", hero);
        const size_t depth = vm.stack_size();
        if (vm.call(uint32_t(function)) && vm.stack_size() > depth) item = vm.pop_int();
        vm.truncate_stack(depth);
        vm.clear_error();
        vm.set_global_instance("SELF", saved);
    }
    if (item < 0 || _heroBag->count(item) <= 0) {
        NSString* world = [_worldFile.lastPathComponent stringByDeletingPathExtension].uppercaseString ?: @"";
        const gp::ItemDef* def = _itemCatalog->def(std::string("ITWR_MAP_") + world.UTF8String);
        item = def && _heroBag->count(def->symbol) > 0 ? def->symbol : -1;
    }
    if (item >= 0) [_uiBridge uiItemAction:GameUiItemActionUse item:item];
}

- (BOOL)heroOwnsMap {
    if (!_heroBag || !_itemCatalog) return NO;
    if (_renderer.gothic1) return !gp::ui_owned_maps_gothic1(*_itemCatalog, *_heroBag).empty();
    for (const gp::InventoryStack& stack : _heroBag->category(*_itemCatalog, gp::ItemCategory::Document)) {
        const gp::ItemDef* def = _itemCatalog->def(stack.item);
        if (def && stack.count > 0 && def->instance.starts_with("ITWR_MAP")) return YES;
    }
    return NO;
}

- (void)applyControlMode {
    if (std::getenv("GP_ENHANCED_CONTROLS")) return;
    _renderer.enhancedControls = [NSUserDefaults.standardUserDefaults boolForKey:@"enhanced_controls"];
#if TARGET_OS_MACCATALYST
    [_macInput reloadOptions];
#endif
}

- (void)applyFrameRate {
    UIScreen* screen = self.view.window.windowScene.screen;
    NSInteger wanted = [NSUserDefaults.standardUserDefaults integerForKey:@"frame_rate"];
    if (const char* value = std::getenv("GP_FPS")) wanted = std::atoi(value);
    if (wanted <= 0) wanted = 60;
    const NSInteger maximum = screen ? screen.maximumFramesPerSecond : 60;
    static_cast<MTKView*>(self.view).preferredFramesPerSecond = std::min(wanted, maximum);
}

- (float)gameOptionValue:(const char*)key fallback:(float)fallback {
    NSString* value = game_option(_gameDirectory, "GAME", key);
    return value ? value.floatValue : fallback;
}

- (void)readControlOptions {
    const float invert = [self gameOption:@"camLookaroundInverse" fallback:0] != 0 ? -1.0f : 1.0f;
    const float horizontal = [self gameOptionValue:"rightStickHorSensitivity" fallback:kSensitivityDefault];
    const float vertical = [self gameOptionValue:"rightStickVerSensitivity" fallback:kSensitivityDefault];
    const float stick = [self gameOptionValue:"leftStickSensitivity" fallback:kSensitivityDefault];
    _lookScale = simd_make_float2(touch_look_sensitivity(horizontal), touch_look_sensitivity(vertical) * invert);
    _stickGain = touch_stick_sensitivity(stick);
}

- (void)applyBloodOption {
    if (_simulationRef) _simulationRef->set_blood_mode([self gameOption:@"bloodDetail" fallback:2]);
}

- (int)gameOption:(NSString*)key fallback:(int)fallback {
    NSString* value = game_option(_gameDirectory, "GAME", key.UTF8String);
    return value ? [value intValue] : fallback;
}

- (void)showBarkFrom:(int32_t)speaker to:(int32_t)listener text:(NSString*)text seconds:(float)seconds {
    if (!_simulationRef || _gameUi.dialogueOpen || text.length == 0) return;
    const BOOL gothic1 = _renderer.gothic1;
    if (![self gameOption:@"subTitles" fallback:gothic1 ? 1 : 0]) return;
    if (!gothic1 && ![self gameOption:@"subTitlesNoise" fallback:0]) return;
    gp::DaedalusVm& vm = _simulationRef->vm();
    gp::DaedalusInstance* talker = speaker >= 0 ? vm.instance_of(uint32_t(speaker)) : nullptr;
    gp::DaedalusInstance* hearer = listener >= 0 ? vm.instance_of(uint32_t(listener)) : nullptr;
    const gp::Population& population = _simulationRef->population();
    gp::DaedalusInstance* hero =
        population.hero < population.npcs.size() ? population.npcs[population.hero].script_instance : nullptr;
    if (!talker) return;
    const BOOL heroInvolved = talker == hero || hearer == hero;
    if (hearer && !heroInvolved) return;
    const gp::ActorScene* actors = [_renderer actorScene];
    const int32_t from = _simulationRef->actor_of_instance(talker);
    const uint32_t heroActor = [self heroActorIndex];
    if (!actors || from < 0 || size_t(from) >= actors->actors.size() || heroActor >= actors->actors.size()) return;
    const gp::Vec3& a = actors->actors[size_t(from)].transform.position;
    const gp::Vec3& b = actors->actors[heroActor].transform.position;
    const float distance = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    auto constant = [&vm](const char* name, float fallback) {
        const int32_t symbol = vm.script().index_of(name);
        if (symbol < 0 || vm.script().symbols[size_t(symbol)].words.empty()) return fallback;
        const int32_t value = vm.script().symbols[size_t(symbol)].words[0];
        return value > 0 ? float(value) : fallback;
    };
    const float reach = gothic1 ? std::min(constant("NPC_MAX_DLG_DIST", 500), heroInvolved ? constant("NPC_MAX_DLG_DIST", 500)
                                                                                          : constant("NPC_MAX_NOISE_DIST", 500))
                                : 1000.0f;
    if (distance > reach) return;
    NSString* name = nil;
    if (talker != hero) {
        const std::string value = vm.get_string(*talker, "C_NPC.NAME", 0);
        if (!value.empty()) name = @(gp::decode_text(value).c_str());
    }
    [_gameUi showBarkFrom:name text:text seconds:seconds];
}

- (void)openSteal {
    gp::DaedalusInstance* victim = _renderer.focusInstance;
    const gp::ActorScene* actors = [_renderer actorScene];
    const uint32_t hero = [self heroActorIndex];
    const NSInteger agent = _renderer.focusAgent;
    if (!victim || !actors || !_simulationRef || hero >= actors->actors.size() || agent < 0) return;
    const uint32_t actor = _simulationRef->agent_actor(size_t(agent));
    if (actor >= actors->actors.size()) return;
    const gp::Vec3& a = actors->actors[hero].transform.position;
    const gp::Vec3& b = actors->actors[actor].transform.position;
    gp::StealVictimState state;
    state.unconscious = _simulationRef->downed(size_t(agent));
    state.body_state = _simulationRef->body_state_of(size_t(agent));
    state.detects_thief = _simulationRef->sees(size_t(agent), hero);
    state.distance_squared = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z);
    const gp::StealAttempt attempt = [_uiBridge openStealOn:victim state:state range:_renderer.stealRange];
    if (attempt.opened) {
        [_renderer playHeroAnimation:@"T_SNEAK_2_STEAL"];
    } else if (!attempt.animation.empty()) {
        [_renderer playHeroAnimation:@(attempt.animation.c_str())];
    }
}

- (uint32_t)heroActorIndex {
    return _simulationRef ? static_cast<uint32_t>(_simulationRef->hero_actor()) : UINT32_MAX;
}

- (void)updateLockpick {
    gp::MobScene* mobs = _uiBridge.mobs;
    BOOL picking = NO;
    if (mobs && _simulationRef) {
        const uint32_t hero = [self heroActorIndex];
        const gp::MobUse* use = mobs->use_of(hero);
        if (use && use->mob >= 0 && !use->leaving && size_t(use->mob) < mobs->mobs().size()) {
            const gp::Mob& mob = mobs->mobs()[size_t(use->mob)];
            picking = mob.locked && mob.state == 0 && !mob.pick_lock_str.empty() && mobs->can_pick(hero);
        }
    }
    if (picking == _lockpicking) return;
    _lockpicking = picking;
    [_controls setActionPad:picking ? ControlPadLockpick : (_renderer.heroRanged ? ControlPadRanged : ControlPadFight)];
    [_controls setPadPinned:picking];
}

- (BOOL)lockpickPressed:(ControlButton)button {
    if (!_lockpicking) return NO;
    gp::MobScene* mobs = _uiBridge.mobs;
    const uint32_t hero = [self heroActorIndex];
    if (!mobs || hero == UINT32_MAX) return YES;
    if (button == ControlButtonPadLeft) mobs->pick_lock(hero, false);
    if (button == ControlButtonPadRight) mobs->pick_lock(hero, true);
    if (button == ControlButtonPadBack) mobs->leave(hero);
    [self updateLockpick];
    return YES;
}

- (void)controlPressed:(ControlButton)button {
    if ((button == ControlButtonPadLeft || button == ControlButtonPadRight || button == ControlButtonPadBack ||
         button == ControlButtonPadForward) &&
        [self lockpickPressed:button]) {
        return;
    }
    switch (button) {
        case ControlButtonJump:
            _jumpPressRole = _controls.jumpRole;
            if (_jumpPressRole == ControlJumpRoleDive) {
                _renderer.heroDive = YES;
            } else if (_jumpPressRole == ControlJumpRoleSurface) {
                _renderer.heroSurface = YES;
            } else {
                _renderer.heroJump = YES;
                _renderer.heroJumpHeld = YES;
            }
            break;
        case ControlButtonWeaponMelee: _renderer.heroDrawMelee = YES; break;
        case ControlButtonWeaponRanged: _renderer.heroDrawRanged = YES; break;
        case ControlButtonInterrupt: _renderer.heroEndTransform = YES; break;
        case ControlButtonPadForward:
            if (!_renderer.heroRanged) _battleAttackUsed = YES;
            [_renderer tapFight:HeroFightTapForward];
            break;
        case ControlButtonPadLeft:
            if (_renderer.heroRanged) {
                [_renderer cycleTarget:-1];
            } else {
                _battleAttackUsed = YES;
                [_renderer tapFight:HeroFightTapLeft];
            }
            break;
        case ControlButtonPadRight:
            if (_renderer.heroRanged) {
                [_renderer cycleTarget:1];
            } else {
                _battleAttackUsed = YES;
                [_renderer tapFight:HeroFightTapRight];
            }
            break;
        case ControlButtonPadBack:
            _battleAttackUsed = YES;
            [_renderer tapFight:HeroFightTapParry];
            break;
        case ControlButtonTarget:
            [_renderer toggleTargetLock];
            [_controls setTargetLocked:_renderer.targetLocked hasTarget:_renderer.focusAgent >= 0];
            break;
        case ControlButtonSneak:
            if (!_renderer.heroSneak && ![self heroCanSneak]) break;
            _renderer.heroSneak = !_renderer.heroSneak;
            [_controls setSneakActive:_renderer.heroSneak];
            break;
        case ControlButtonAction:
            _actionKeyStart = CACurrentMediaTime();
            if (_renderer.heroArmed) {
                _renderer.targetHold = YES;
                if (_renderer.heroMagic) {
                    _renderer.heroAttack = YES;
                } else if (!_renderer.heroRanged) {
                    [self battleAttackDown];
                }
                break;
            }
            if (_renderer.focusAgent >= 0 && _simulationRef && _simulationRef->downed(size_t(_renderer.focusAgent))) {
                [_renderer performAction];
                break;
            }
            if (_renderer.focusAgent >= 0 && _simulationRef && _renderer.heroSneak && _renderer.gothic1) {
                [self openSteal];
                break;
            }
            if (_renderer.focusAgent >= 0 && _simulationRef) {
                if (!_renderer.heroStanding) break;
                gp::UiDialogueSession* session = [_uiBridge uiDialogue];
                if (!session || !session->active()) _simulationRef->hero_talks_to(size_t(_renderer.focusAgent));
                break;
            }
            [_renderer performAction];
            break;
        case ControlButtonStatus: [_gameUi openStatus]; break;
        case ControlButtonMap: [self openMap]; break;
        case ControlButtonWeapon: [self weaponKeyDown]; break;
        case ControlButtonLog: [_gameUi openJournal]; break;
        case ControlButtonMenu:
            if ([self menuAllowed]) [_gameUi openMenu];
            break;
        case ControlButtonInventory:
            if (!_simulationRef || !_simulationRef->mod_inventory_locked()) [_gameUi openInventory];
            break;
        default: break;
    }
}

- (void)battleAttackDown {
    if (_renderer.heroRunning) {
        [_renderer tapFight:HeroFightTapForward];
        _battleAttackUsed = YES;
    } else if (_renderer.heroAttacking) {
        [_renderer pressAttack];
    }
}

- (void)battleAttackUp {
    if (CACurrentMediaTime() - _actionKeyStart > kBattleAttackLongPress) return;
    if (_renderer.heroRunning) {
        [_renderer tapFight:HeroFightTapForward];
        _battleAttackUsed = YES;
        return;
    }
    if (_battleAttackUsed) {
        _battleAttackUsed = NO;
        return;
    }
    [_renderer tapFight:HeroFightTapForward];
}

- (void)reportGaps:(gp::DaedalusVm&)vm {
    std::vector<std::string> missing;
    for (const gp::DaedalusSymbol& symbol : vm.script().symbols) {
        if (!(symbol.flags & gp::kDaedalusExternal)) continue;
        if (!vm.external(symbol.name)) missing.push_back(symbol.name);
    }
    std::sort(missing.begin(), missing.end());
    std::string line;
    for (const std::string& name : missing) line += " " + name;
    NSLog(@"GothicPort: gaps %zu externals without an implementation:%s", missing.size(), line.c_str());
}

- (void)refreshWeaponIcons {
    if (!_heroBag || !_itemCatalog || !_gameUi) return;
    const int32_t meleeItem = _heroBag->equipped(gp::EquipSlot::Melee);
    const int32_t rangedItem = _heroBag->equipped(gp::EquipSlot::Ranged);
    UIImage* melee = meleeItem >= 0 ? [_gameUi iconForUiItem:gp::build_ui_item(*_itemCatalog, meleeItem, 1, true)] : nil;
    UIImage* ranged = rangedItem >= 0 ? [_gameUi iconForUiItem:gp::build_ui_item(*_itemCatalog, rangedItem, 1, true)] : nil;
    [_controls setMeleeIcon:melee];
    [_controls setRangedIcon:ranged];
}

- (void)refreshHeroWeapons {
    if (!_heroBag || !_itemCatalog) return;
    const int32_t meleeItem = _heroBag->equipped(gp::EquipSlot::Melee);
    const int32_t rangedItem = _heroBag->equipped(gp::EquipSlot::Ranged);
    if (meleeItem == _heroMeleeItem && rangedItem == _heroRangedItem) return;
    _heroMeleeItem = meleeItem;
    _heroRangedItem = rangedItem;
    gp::WeaponMode melee = gp::WeaponMode::Fist;
    gp::WeaponMode ranged = gp::WeaponMode::Bow;
    NSString* meleeVisual = @"";
    NSString* rangedVisual = @"";
    if (const gp::ItemDef* def = meleeItem >= 0 ? _itemCatalog->def(meleeItem) : nullptr) {
        melee = def->kind == gp::ItemKind::MeleeTwoHanded ? gp::WeaponMode::Melee2H : gp::WeaponMode::Melee1H;
        meleeVisual = [NSString stringWithUTF8String:def->visual.c_str()];
        if (_simulationRef) _simulationRef->set_hero_weapon(def->instance);
    }
    if (const gp::ItemDef* def = rangedItem >= 0 ? _itemCatalog->def(rangedItem) : nullptr) {
        ranged = def->kind == gp::ItemKind::Crossbow ? gp::WeaponMode::Crossbow : gp::WeaponMode::Bow;
        rangedVisual = [NSString stringWithUTF8String:def->visual.c_str()];
    }
    [_renderer setHeroWeapons:melee ranged:ranged meleeVisual:meleeVisual rangedVisual:rangedVisual];
    [_controls setRangedAvailable:rangedItem >= 0];
    [_controls setMeleeArmed:meleeItem >= 0];
}

- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer*)recognizer {
    if (![recognizer isKindOfClass:UIPinchGestureRecognizer.class] || recognizer.numberOfTouches < 2) return YES;
    const CGFloat half = self.view.bounds.size.width * 0.5;
    for (NSUInteger i = 0; i < recognizer.numberOfTouches; ++i) {
        if ([recognizer locationOfTouch:i inView:self.view].x < half) return NO;
    }
    return !_gameUi.screenOpen && !_gameUi.dialogueOpen;
}

- (void)pinched:(UIPinchGestureRecognizer*)pinch {
    if (pinch.state == UIGestureRecognizerStateBegan) {
        _lookTouch = nil;
        _renderer.lookActive = NO;
    }
    if (pinch.state != UIGestureRecognizerStateChanged) {
        if (pinch.state == UIGestureRecognizerStateEnded) {
            [NSUserDefaults.standardUserDefaults setFloat:_renderer.cameraZoom forKey:@"camera_zoom"];
        }
        return;
    }
    [_renderer zoomCamera:float(pinch.scale)];
    pinch.scale = 1;
}

- (BOOL)heroCanSneak {
    if (_renderer.heroMonster) return NO;
    if (!_progression || _sneakTalent < 0) return NO;
    if (std::getenv("GP_HERO_SNEAK")) return YES;
    return _progression->talent(size_t(_sneakTalent)) > 0 ? YES : NO;
}

- (void)applyGraphicsSettings {
    if (!_renderer) return;
    [_renderer applyGraphics:app_graphics_settings() view:static_cast<MTKView*>(self.view)];
    [self rebuildSceneIfNeeded];
}

- (void)rebuildSceneIfNeeded {
    if (!_renderer || !_sceneData || !_sceneWorld || !_sceneVfs || _sceneBuilding) return;
    const gp::GraphicsSettings graphics = app_graphics_settings();
    const uint32_t key = scene_processing_key(graphics);
    if (key == _sceneKey) return;
    _sceneBuilding = YES;
    const std::shared_ptr<gp::World> world = _sceneWorld;
    const std::shared_ptr<const gp::Vfs> vfs = _sceneVfs;
    const std::vector<float> settle = _settleApplied;
    NSString* worldName = _sceneWorldName;
    NSString* cacheDirectory = _cacheDirectory;
    __weak GameViewController* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const auto start = std::chrono::steady_clock::now();
        std::shared_ptr<gp::SceneGeometry> scene;
        SceneProcessing processed;
        try {
            scene = std::make_shared<gp::SceneGeometry>(gp::build_scene(*world, *vfs, {}, &settle));
            processed = process_scene(scene, *world, graphics, worldName, cacheDirectory, [](const char*) {});
        } catch (const std::bad_alloc&) {
            NSLog(@"GothicPort: out of memory rebuilding the scene geometry");
            scene.reset();
        }
        NSLog(@"GothicPort: scene geometry rebuilt in %.0f ms",
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        NSString* lightmapCache = processed.cache_path.empty()
                                      ? @""
                                      : @((processed.cache_path.substr(0, processed.cache_path.size() - 6) + ".lightmaps").c_str());
        const uint64_t lightmapKey = processed.cache_key;
        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* owner = weakSelf;
            if (!owner) return;
            owner->_sceneBuilding = NO;
            if (scene && owner->_sceneWorld == world && scene_processing_key(app_graphics_settings()) == key) {
                [owner adoptScene:scene key:key lightmapCache:lightmapCache lightmapKey:lightmapKey];
            }
            [owner rebuildSceneIfNeeded];
        });
    });
}

- (void)adoptScene:(std::shared_ptr<gp::SceneGeometry>)scene
               key:(uint32_t)key
     lightmapCache:(NSString*)lightmapCache
       lightmapKey:(uint64_t)lightmapKey {
    _sceneKey = key;
    if (_triggers) _triggers->mirror_scene(scene.get());
    [_renderer setLightmapCache:lightmapCache key:lightmapKey];
    if (![_renderer replaceScene:scene view:static_cast<MTKView*>(self.view)]) {
        if (_triggers) _triggers->mirror_scene(_sceneData.get());
        return;
    }
    _sceneData = scene;
}

- (void)screenOpened:(BOOL)open {
    MTKView* metalView = static_cast<MTKView*>(self.view);
    const BOOL pause = open && _gameUi.pausesWorld;
    if (pause && !metalView.paused) [self takeThumbnail:metalView];
    metalView.paused = pause;
    _renderer.inventoryOpen = open && _gameUi.inventoryOpen;
    if (_simulationRef) _simulationRef->set_hero_inventory_open(open && (_gameUi.inventoryOpen || _uiBridge.uiStealOpen));
    _controls.hidden = open || !_renderer.heroMode;
    [GameAudio.shared setMenuOpen:open && _gameUi.pausesWorld];
    GameHaptics.shared.suspended = open && _gameUi.pausesWorld;
    if (!open) {
        [self applyBloodOption];
        return;
    }
    [self stopWeaponKey];
    _moveTouch = nil;
    _lookTouch = nil;
    _renderer.moveInput = simd_make_float2(0, 0);
    _renderer.lookActive = NO;
    [_controls hideStick];
}

- (void)controlReleased:(ControlButton)button {
    switch (button) {
        case ControlButtonAction:
            _renderer.heroAttack = NO;
            _renderer.targetHold = NO;
            if (_renderer.heroArmed && !_renderer.heroMagic && !_renderer.heroRanged) [self battleAttackUp];
            break;
        case ControlButtonJump:
            _renderer.heroSurface = NO;
            _renderer.heroJumpHeld = NO;
            break;
        case ControlButtonPadForward: _renderer.heroAttack = NO; break;
        case ControlButtonPadLeft: _renderer.heroAttackLeft = NO; break;
        case ControlButtonPadRight: _renderer.heroAttackRight = NO; break;
        case ControlButtonPadBack: _renderer.heroParry = NO; break;
        case ControlButtonWeapon: [self weaponKeyUp]; break;
        default: break;
    }
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
#if TARGET_OS_MACCATALYST
    return;
#endif
    const CGFloat half = self.view.bounds.size.width * 0.5;
    for (UITouch* touch in touches) {
        const CGPoint point = [touch locationInView:self.view];
        if (point.x < half && !_moveTouch && !_controls.padVisible) {
            _moveTouch = touch;
            _moveOrigin = point;
            [_controls showStickAt:point knob:point];
        } else if (point.x >= half && !_lookTouch) {
            _lookTouch = touch;
            _lookLast = point;
            _renderer.lookActive = YES;
        }
    }
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for (UITouch* touch in touches) {
        const CGPoint point = [touch locationInView:self.view];
        if (touch == _moveTouch) {
            simd_float2 stick = simd_make_float2(float((point.x - _moveOrigin.x) / kStickRadius),
                                                 float((point.y - _moveOrigin.y) / kStickRadius)) * _stickGain;
            const float length = simd_length(stick);
            if (length > 1.0f) {
                stick /= length;
            }
            _renderer.moveInput = stick;
            [_controls showStickAt:_moveOrigin
                              knob:CGPointMake(_moveOrigin.x + stick.x * kStickRadius,
                                               _moveOrigin.y + stick.y * kStickRadius)];
        } else if (touch == _lookTouch) {
            [_renderer addLookDelta:simd_make_float2(float(point.x - _lookLast.x), float(point.y - _lookLast.y)) * _lookScale];
            _lookLast = point;
        }
    }
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self releaseTouches:touches];
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self releaseTouches:touches];
}

- (void)releaseTouches:(NSSet<UITouch*>*)touches {
    for (UITouch* touch in touches) {
        if (touch == _moveTouch) {
            _moveTouch = nil;
            _renderer.moveInput = simd_make_float2(0, 0);
            [_controls hideStick];
        } else if (touch == _lookTouch) {
            _lookTouch = nil;
            _renderer.lookActive = NO;
        }
    }
}

- (NSString*)scriptString:(const char*)name fallback:(NSString*)fallback {
    if (!_simulationRef) return fallback;
    const gp::DaedalusScript& script = _simulationRef->vm().script();
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[size_t(symbol)].strings.empty()) return fallback;
    const std::string& value = script.symbols[size_t(symbol)].strings[0];
    return value.empty() ? fallback : @(gp::decode_text(value).c_str()) ?: fallback;
}

- (void)showDeathText {
#if !TARGET_OS_MACCATALYST
    if (!_progression) return;
    NSString* text = [self scriptString:"_STR_MESSAGE_GAMEOVER" fallback:@"The End"];
    _progression->show_screen_message(text.UTF8String, -1, -1, "FONT_OLD_20_WHITE.TGA", kDeathTextSeconds);
#endif
}

- (void)pollChapter {
    if (!_progression || !_progression->chapter_pending() || !_worldShown || _loadingView || _savingView) return;
    if (_gameUi.screenOpen || _gameUi.chapterOpen || _renderer.worldHeld || ![self saveAllowed]) return;
    gp::ChapterIntro intro;
    if (!_progression->take_chapter_intro(intro)) return;
    if (!intro.sound.empty()) [GameAudio.shared playInterfaceSound:@(intro.sound.c_str())];
    _renderer.worldHeld = YES;
    [self screenOpened:YES];
    __weak GameViewController* weakSelf = self;
    [_gameUi showChapter:@(gp::decode_text(intro.title).c_str()) ?: @""
                subtitle:@(gp::decode_text(intro.subtitle).c_str()) ?: @""
                 texture:@(intro.texture.c_str())
               titleFont:[self scriptString:"TEXT_FONT_20" fallback:@"font_old_20_white.tga"]
            subtitleFont:[self scriptString:"TEXT_FONT_10" fallback:@"font_old_10_white.tga"]
                 seconds:double(intro.wait_ms) / 1000.0
              completion:^{
                  GameViewController* owner = weakSelf;
                  if (!owner) return;
                  owner->_renderer.worldHeld = NO;
                  [owner screenOpened:NO];
              }];
}

- (void)finishPendingExit {
    const NSInteger pending = _exitPending;
    if (pending == kExitNone) return;
    _exitPending = kExitNone;
    if (pending == kExitGame) {
        if (_closeHandler) _closeHandler();
        return;
    }
    _renderer.worldHeld = YES;
    _controls.hidden = YES;
    [_gameUi openMainMenu];
}

- (void)dealloc {
#if TARGET_OS_MACCATALYST
    [_macInput stop];
#endif
    [_lockTimer invalidate];
    [_textureTimer invalidate];
    [_uiBridge stopTicking];
    [_renderer setInteraction:nullptr];
    [GameAudio.shared stopWorldOf:_simulationRef.get() dialogue:[_uiBridge existingDialogue]];
}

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

#if TARGET_OS_MACCATALYST
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    UIScreen* screen = self.view.window.windowScene.screen;
    const CGFloat height = CGRectGetHeight(self.view.bounds);
    if (!screen || height <= 0 || std::getenv("GP_RENDER_SCALE")) return;
    const CGFloat lines = mac_game_resolution([self macGameDirectory]).height;
    const CGFloat scale = std::clamp(lines / height, screen.nativeScale * 0.25, screen.nativeScale);
    if (std::fabs(self.view.contentScaleFactor - scale) > 0.001) self.view.contentScaleFactor = scale;
}

- (BOOL)prefersPointerLocked {
    return _macInput.wantsPointerLock;
}

- (WorldRenderer*)macRenderer {
    return _renderer;
}

- (GameUiView*)macGameUi {
    return _gameUi;
}

- (NSString*)macGameDirectory {
    return _gameDirectory;
}

- (BOOL)macLockpickPressed:(ControlButton)button {
    return [self lockpickPressed:button];
}

- (void)macSpellKey:(NSInteger)key {
    [self spellKey:key];
}

- (void)macPointerLockChanged {
    [self setNeedsUpdateOfPrefersPointerLocked];
}

- (void)macScriptKey:(uint16_t)code down:(BOOL)down {
    [_uiBridge uiScriptKey:int32_t(code) down:down];
}

- (BOOL)macScriptDialogueKey:(uint16_t)code {
    return [_uiBridge uiScriptDialogueKey:int32_t(code)];
}

- (void)macPlayerHotkey:(NSString*)function {
    if (!_simulationRef || !_renderer.heroMode) return;
    gp::DaedalusVm& vm = _simulationRef->vm();
    const int32_t index = vm.script().index_of(function.UTF8String);
    if (index < 0 || vm.script().symbols[size_t(index)].type != gp::DaedalusType::Function) return;
    const gp::Population& population = _simulationRef->population();
    gp::DaedalusInstance* hero =
        population.hero < population.npcs.size() ? population.npcs[population.hero].script_instance : nullptr;
    gp::DaedalusInstance* saved = vm.global_instance("SELF");
    vm.set_global_instance("SELF", hero);
    const size_t depth = vm.stack_size();
    vm.call(uint32_t(index));
    vm.truncate_stack(depth);
    vm.clear_error();
    vm.set_global_instance("SELF", saved);
}
#endif

@end
