#include "gp/vob.h"

#include "gp/vfs.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <cstring>
#include <fstream>
#include <sstream>

namespace gp {

namespace {

constexpr size_t kPackedPositionOffset = 24;
constexpr size_t kPackedRotationOffset = 36;
constexpr size_t kPackedFlagsOffset = 72;
constexpr size_t kPackedStrengthOffset = 75;
constexpr size_t kPackedFarClipScaleOffset = 79;

std::string as_string(std::span<const std::byte> bytes) {
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

bool ends_with_pfx(const std::string& name) {
    if (name.size() < 4) return false;
    std::string tail = name.substr(name.size() - 4);
    for (char& c : tail) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return tail == ".PFX";
}

void start_pfx(Vob& vob) {
    if (ends_with_pfx(vob.visual)) return;
    std::string base = vob.pfx_name;
    while (ends_with_pfx(base)) base.resize(base.size() - 4);
    if (base.empty()) return;
    vob.visual = base + ".PFX";
    vob.show_visual = true;
}

void apply_value(const ArchiveEntry& entry, Vob& vob) {
    const auto& v = entry.value;
    if (entry.key == "dataRaw" && v.size() > kPackedFlagsOffset) {
        std::memcpy(&vob.bbox.min, v.data(), 12);
        std::memcpy(&vob.bbox.max, v.data() + 12, 12);
        std::memcpy(&vob.transform.position, v.data() + kPackedPositionOffset, 12);
        std::memcpy(vob.transform.rotation.data(), v.data() + kPackedRotationOffset, 36);
        const auto flags = std::to_integer<uint8_t>(v[kPackedFlagsOffset]);
        vob.show_visual = flags & 1;
        vob.camera_align = (flags >> 1) & 3;
        vob.cd_static = (flags >> 3) & 1;
        vob.cd_dyn = (flags >> 4) & 1;
        vob.dyn_shadow = (flags >> 6) & 3;
        if (v.size() >= kPackedStrengthOffset + 4) {
            const uint32_t bits = std::to_integer<uint32_t>(v[kPackedFlagsOffset + 1]) |
                                  (std::to_integer<uint32_t>(v[kPackedFlagsOffset + 2]) << 8);
            vob.visual_ani_mode = static_cast<uint8_t>((bits >> 8) & 3);
            std::memcpy(&vob.visual_ani_strength, v.data() + kPackedStrengthOffset, 4);
        }
        if (v.size() >= kPackedFarClipScaleOffset + 4) {
            std::memcpy(&vob.far_clip_scale, v.data() + kPackedFarClipScaleOffset, 4);
        }
    } else if (entry.key == "bbox3DWS" && v.size() == 24) {
        std::memcpy(&vob.bbox.min, v.data(), 12);
        std::memcpy(&vob.bbox.max, v.data() + 12, 12);
    } else if (entry.key == "trafoOSToWSPos" && v.size() == 12) {
        std::memcpy(&vob.transform.position, v.data(), 12);
    } else if (entry.key == "trafoOSToWSRot" && v.size() == 36) {
        std::memcpy(vob.transform.rotation.data(), v.data(), 36);
    } else if (entry.key == "vobName" && entry.type == ArchiveValueType::String) {
        vob.name = as_string(v);
    } else if (entry.key == "visual" && entry.type == ArchiveValueType::String) {
        vob.visual = as_string(v);
    } else if (entry.key == "useWithItem" && entry.type == ArchiveValueType::String) {
        vob.use_with_item = as_string(v);
    } else if (entry.key == "fireSlot" && entry.type == ArchiveValueType::String) {
        vob.fire_slot = as_string(v);
    } else if (entry.key == "lensflareFX" && entry.type == ArchiveValueType::String) {
        vob.lens_flare = as_string(v);
    } else if (entry.key == "pfxName" && entry.type == ArchiveValueType::String) {
        vob.pfx_name = as_string(v);
    } else if (entry.key == "pfxStartOn" && !v.empty()) {
        if (vob.class_name.starts_with("zCPFXControler")) {
            vob.pfx_controller = true;
            vob.pfx_start_on = std::to_integer<uint8_t>(v[0]) != 0;
            start_pfx(vob);
        }
    } else if (entry.key == "fireVobtreeName" && entry.type == ArchiveValueType::String) {
        vob.fire_vobtree = as_string(v);
    } else if (entry.key == "dynShadow" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        vob.dyn_shadow = static_cast<uint8_t>(value);
    } else if (entry.key == "visualAniMode" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        vob.visual_ani_mode = static_cast<uint8_t>(value);
    } else if (entry.key == "vobFarClipZScale" && v.size() == 4) {
        std::memcpy(&vob.far_clip_scale, v.data(), 4);
    } else if (entry.key == "visualAniModeStrength" && v.size() == 4) {
        std::memcpy(&vob.visual_ani_strength, v.data(), 4);
    } else if (entry.key == "cdStatic" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        vob.cd_static = value != 0;
    } else if (entry.key == "cdDyn" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        vob.cd_dyn = value != 0;
    } else if (entry.key == "startOn" && !v.empty()) {
        vob.start_on = std::to_integer<uint8_t>(v[0]) != 0;
    } else if (entry.key == "showVisual" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        vob.show_visual = value != 0;
    } else if (entry.key == "visualCamAlign" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        vob.camera_align = static_cast<uint8_t>(value);
    }
}

uint32_t as_u32(std::span<const std::byte> v) {
    uint32_t value = 0;
    if (v.size() >= 4) std::memcpy(&value, v.data(), 4);
    return value;
}

float as_f32(std::span<const std::byte> v) {
    float value = 0;
    if (v.size() >= 4) std::memcpy(&value, v.data(), 4);
    return value;
}

uint32_t as_int(std::span<const std::byte> v) {
    uint32_t value = 0;
    std::memcpy(&value, v.data(), std::min<size_t>(v.size(), 4));
    return value;
}

TriggerKind trigger_kind(const std::string& class_name) {
    const std::string head = class_name.substr(0, class_name.find(':'));
    if (head == "zCMover") return TriggerKind::Mover;
    if (head == "zCTriggerList") return TriggerKind::List;
    if (head == "oCTriggerScript") return TriggerKind::Script;
    if (head == "oCTriggerChangeLevel") return TriggerKind::ChangeLevel;
    if (head == "zCTrigger") return TriggerKind::Trigger;
    if (head == "zCTriggerUntouch") return TriggerKind::Untouch;
    if (head == "zCTriggerWorldStart") return TriggerKind::WorldStart;
    if (head == "zCMessageFilter") return TriggerKind::Filter;
    if (head == "zCCodeMaster") return TriggerKind::CodeMaster;
    if (head == "oCTouchDamage" || head == "zCTouchDamage") return TriggerKind::TouchDamage;
    if (head == "zCEarthquake") return TriggerKind::Earthquake;
    return TriggerKind::None;
}

std::string upper_text(std::span<const std::byte> v) {
    std::string text = as_string(v);
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

void apply_trigger_value(const ArchiveEntry& entry, TriggerInfo& t) {
    const auto& v = entry.value;
    const std::string& key = entry.key;
    const bool text = entry.type == ArchiveValueType::String;
    static const char* kSfx[] = {"sfxOpenStart", "sfxOpenEnd", "sfxMoving", "sfxCloseStart",
                                 "sfxCloseEnd", "sfxLock", "sfxUnlock", "sfxUseLocked"};
    static const char* kDamage[] = {"Barrier", "Blunt", "Edge", "Fire", "Fly", "Magic", "Point", "Fall"};
    if (key == "triggerTarget" && text) {
        t.target = upper_text(v);
    } else if (key == "flags" && !v.empty()) {
        t.flags = std::to_integer<uint8_t>(v[0]);
    } else if (key == "filterFlags" && !v.empty()) {
        t.filter = std::to_integer<uint8_t>(v[0]);
    } else if (key == "respondToVobName" && text) {
        t.respond_to = upper_text(v);
    } else if (key == "numCanBeActivated") {
        t.can_activate = static_cast<int32_t>(as_int(v));
    } else if (key == "retriggerWaitSec") {
        t.retrigger_wait = as_f32(v);
    } else if (key == "damageThreshold") {
        t.damage_threshold = as_f32(v);
    } else if (key == "fireDelaySec") {
        t.fire_delay = as_f32(v);
    } else if (key == "listProcess") {
        t.list_process = as_int(v);
    } else if (key.starts_with("triggerTarget") && key.size() == 14 && text) {
        const int slot = key[13] - '0';
        if (slot >= 0 && slot < 6) t.list_targets[size_t(slot)] = upper_text(v);
    } else if (key.starts_with("fireDelay") && key.size() == 10) {
        const int slot = key[9] - '0';
        if (slot >= 0 && slot < 6) t.list_delays[size_t(slot)] = as_f32(v);
    } else if (key == "scriptFunc" && text) {
        t.script_func = upper_text(v);
    } else if (key == "levelName" && text) {
        t.level_name = upper_text(v);
    } else if (key == "startVobName" && text) {
        t.start_vob = upper_text(v);
    } else if (key == "onTrigger") {
        t.on_trigger = as_int(v);
    } else if (key == "onUntrigger") {
        t.on_untrigger = as_int(v);
    } else if (key == "orderRelevant") {
        t.order_relevant = as_int(v) != 0;
    } else if (key == "firstFalseIsFailure") {
        t.first_false_failure = as_int(v) != 0;
    } else if (key == "triggerTargetFailure" && text) {
        t.failure_target = upper_text(v);
    } else if (key == "untriggerCancels") {
        t.untrigger_cancels = as_int(v) != 0;
    } else if (key.starts_with("slaveVobName") && key.size() == 13 && text) {
        const int slot = key[12] - '0';
        if (slot >= 0 && slot < 6) t.slaves[size_t(slot)] = upper_text(v);
    } else if (key == "fireOnlyFirstTime") {
        t.fire_only_first = as_int(v) != 0;
    } else if (key == "moverBehavior") {
        t.behavior = as_int(v);
    } else if (key == "touchBlockerDamage") {
        t.touch_blocker_damage = as_f32(v);
    } else if (key == "stayOpenTimeSec") {
        t.stay_open = as_f32(v);
    } else if (key == "moverLocked") {
        t.locked = as_int(v) != 0;
    } else if (key == "autoLinkEnabled") {
        t.auto_link = as_int(v) != 0;
    } else if (key == "autoRotate") {
        t.auto_rotate = as_int(v) != 0;
    } else if (key == "moveSpeed") {
        t.move_speed = as_f32(v);
    } else if (key == "posLerpType") {
        t.lerp = as_int(v);
    } else if (key == "speedType") {
        t.speed_type = as_int(v);
    } else if (key == "keyframes") {
        const size_t count = v.size() / 28;
        t.keys.resize(count);
        for (size_t k = 0; k < count; ++k) {
            std::memcpy(&t.keys[k].position, v.data() + k * 28, 12);
            std::memcpy(t.keys[k].rotation.data(), v.data() + k * 28 + 12, 16);
        }
    } else if (key == "damage") {
        t.damage = as_f32(v);
    } else if (key == "damageRepeatDelaySec") {
        t.damage_repeat = as_f32(v);
    } else if (key == "damageVolDownScale") {
        t.damage_scale = as_f32(v);
    } else if (key == "damageCollType") {
        t.damage_shape = as_int(v);
    } else if (key == "radius") {
        t.quake_radius = as_f32(v);
    } else if (key == "timeSec") {
        t.quake_time = as_f32(v);
    } else if (key == "amplitudeCM" && v.size() >= 12) {
        std::memcpy(&t.quake_amplitude, v.data(), 12);
    } else {
        for (size_t i = 0; i < std::size(kSfx); ++i) {
            if (key == kSfx[i] && text) t.sfx[i] = upper_text(v);
        }
        for (size_t i = 0; i < std::size(kDamage); ++i) {
            if (key == kDamage[i] && as_int(v) != 0) t.damage_mask |= 1u << i;
        }
        if (key == "damageTypeDefault") t.damage_mask |= as_int(v);
    }
}

void classify_mob(const std::string& class_name, MobInfo& mob) {
    const std::string head = class_name.substr(0, class_name.find(':'));
    if (head != "oCMOB" && !head.starts_with("oCMob")) return;
    mob.present = true;
    mob.interactive = head != "oCMOB";
    mob.lockable = head == "oCMobLockable" || head == "oCMobContainer" || head == "oCMobDoor";
    mob.container = head == "oCMobContainer";
    mob.item_slot = head == "oCMobItemSlot";
}

void apply_mob_value(const ArchiveEntry& entry, MobInfo& mob) {
    const auto& v = entry.value;
    const bool text = entry.type == ArchiveValueType::String;
    if (entry.key == "focusName" && text) {
        mob.focus_name = as_string(v);
    } else if (entry.key == "hitpoints") {
        mob.hitpoints = static_cast<int32_t>(as_u32(v));
    } else if (entry.key == "damage") {
        mob.damage = static_cast<int32_t>(as_u32(v));
    } else if (entry.key == "moveable") {
        mob.moveable = as_u32(v) != 0;
    } else if (entry.key == "takeable") {
        mob.takeable = as_u32(v) != 0;
    } else if (entry.key == "focusOverride") {
        mob.focus_override = as_u32(v) != 0;
    } else if (entry.key == "soundMaterial") {
        mob.sound_material = as_u32(v);
    } else if (entry.key == "visualDestroyed" && text) {
        mob.visual_destroyed = as_string(v);
    } else if (entry.key == "owner" && text) {
        mob.owner = as_string(v);
    } else if (entry.key == "ownerGuild" && text) {
        mob.owner_guild = as_string(v);
    } else if (entry.key == "isDestroyed") {
        mob.destroyed = as_u32(v) != 0;
    } else if (entry.key == "stateNum") {
        mob.state_num = static_cast<int32_t>(as_u32(v));
    } else if (entry.key == "triggerTarget" && text) {
        mob.trigger_target = as_string(v);
    } else if (entry.key == "conditionFunc" && text) {
        mob.condition_func = as_string(v);
    } else if (entry.key == "onStateFunc" && text) {
        mob.on_state_func = as_string(v);
    } else if (entry.key == "rewind") {
        mob.rewind = as_u32(v) != 0;
    } else if (entry.key == "locked") {
        mob.locked = as_u32(v) != 0;
    } else if (entry.key == "keyInstance" && text) {
        mob.key_instance = as_string(v);
    } else if (entry.key == "pickLockStr" && text) {
        mob.pick_lock_str = as_string(v);
    } else if (entry.key == "contains" && text) {
        mob.contains = as_string(v);
    } else if (entry.key == "insertedItem" && text) {
        mob.inserted_item = as_string(v);
    } else if (entry.key == "itemRemoveable") {
        mob.item_removeable = as_u32(v) != 0;
    }
}

void apply_light_value(const ArchiveEntry& entry, LightInfo& light) {
    const auto& v = entry.value;
    if (entry.key == "lightType") {
        light.type = as_u32(v);
    } else if (entry.key == "range") {
        light.range = as_f32(v);
    } else if (entry.key == "color" && v.size() >= 3) {
        light.color = Vec3{float(std::to_integer<uint8_t>(v[2])), float(std::to_integer<uint8_t>(v[1])),
                           float(std::to_integer<uint8_t>(v[0]))};
    } else if (entry.key == "lightStatic") {
        light.is_static = as_u32(v) != 0;
    } else if (entry.key == "turnedOn") {
        light.turned_on = as_u32(v) != 0;
    } else if (entry.key == "rangeAniScale") {
        std::istringstream in(as_string(v));
        float value = 0;
        while (in >> value) light.range_scale.push_back(value);
    } else if (entry.key == "rangeAniFPS") {
        light.range_fps = as_f32(v);
    } else if (entry.key == "rangeAniSmooth") {
        light.range_smooth = as_u32(v) != 0;
    } else if (entry.key == "colorAniList") {
        std::string text = as_string(v);
        for (char& c : text) {
            if (c == '(' || c == ')') c = ' ';
        }
        std::istringstream in(text);
        float r = 0, g = 0, b = 0;
        while (in >> r >> g >> b) light.colors.push_back(Vec3{r, g, b});
    } else if (entry.key == "colorAniFPS") {
        light.color_fps = as_f32(v);
    } else if (entry.key == "colorAniSmooth") {
        light.color_smooth = as_u32(v) != 0;
    }
}

void apply_sound_value(const ArchiveEntry& entry, SoundInfo& sound) {
    const auto& v = entry.value;
    if (entry.key == "sndName" && entry.type == ArchiveValueType::String) {
        sound.name = as_string(v);
    } else if (entry.key == "sndName2" && entry.type == ArchiveValueType::String) {
        sound.name_night = as_string(v);
    } else if (entry.key == "sndVolume") {
        sound.volume = as_f32(v);
    } else if (entry.key == "sndRadius") {
        sound.radius = as_f32(v);
    } else if (entry.key == "sndMode") {
        sound.mode = as_u32(v);
    } else if (entry.key == "sndRandDelay") {
        sound.random_delay = as_f32(v);
    } else if (entry.key == "sndRandDelayVar") {
        sound.random_delay_var = as_f32(v);
    } else if (entry.key == "sndStartOn") {
        sound.start_on = as_u32(v) != 0;
    } else if (entry.key == "sndAmbient3D") {
        sound.ambient_3d = as_u32(v) != 0;
    } else if (entry.key == "sndObstruction") {
        sound.obstruction = as_u32(v) != 0;
    } else if (entry.key == "sndConeAngle") {
        sound.cone_angle = as_f32(v);
    } else if (entry.key == "sndVolType") {
        sound.volume_type = as_u32(v);
    } else if (entry.key == "sndStartTime") {
        sound.start_time = as_f32(v);
    } else if (entry.key == "sndEndTime") {
        sound.end_time = as_f32(v);
    }
}

void apply_music_value(const ArchiveEntry& entry, MusicInfo& music) {
    const auto& v = entry.value;
    if (entry.key == "enabled") {
        music.enabled = as_u32(v) != 0;
    } else if (entry.key == "priority") {
        music.priority = int32_t(as_u32(v));
    } else if (entry.key == "ellipsoid") {
        music.ellipsoid = as_u32(v) != 0;
    } else if (entry.key == "reverbLevel") {
        music.reverb_level = as_f32(v);
    } else if (entry.key == "volumeLevel") {
        music.volume_level = as_f32(v);
    } else if (entry.key == "loop") {
        music.loop = as_u32(v) != 0;
    }
}

void apply_zone_value(const ArchiveEntry& entry, ZoneInfo& zone) {
    const auto& v = entry.value;
    if (entry.key == "fogRangeCenter" && v.size() == 4) {
        std::memcpy(&zone.fog_range, v.data(), 4);
    } else if (entry.key == "innerRangePerc" && v.size() == 4) {
        std::memcpy(&zone.inner_range, v.data(), 4);
    } else if (entry.key == "fogColor" && v.size() >= 3) {
        zone.fog_color = Vec3{float(std::to_integer<uint8_t>(v[2])), float(std::to_integer<uint8_t>(v[1])),
                              float(std::to_integer<uint8_t>(v[0]))};
    } else if (entry.key == "fadeOutSky" && !v.empty()) {
        zone.fade_out_sky = std::to_integer<uint8_t>(v[0]) != 0;
    } else if (entry.key == "overrideColor" && !v.empty()) {
        zone.override_color = std::to_integer<uint8_t>(v[0]) != 0;
    } else if (entry.key == "vobFarPlaneZ" && v.size() == 4) {
        std::memcpy(&zone.vob_far_plane, v.data(), 4);
    }
}

void apply_camera_value(const ArchiveEntry& entry, CameraTrajectoryInfo& camera) {
    const auto& v = entry.value;
    const std::string& key = entry.key;
    if (key == "camTrjFOR") {
        camera.camera_frame = as_int(v);
    } else if (key == "targetTrjFOR") {
        camera.target_frame = as_int(v);
    } else if (key == "loopMode") {
        camera.loop = as_int(v);
    } else if (key == "splLerpMode") {
        camera.lerp = as_int(v);
    } else if (key == "ignoreFORVobRotCam") {
        camera.ignore_frame_rotation_camera = as_int(v) != 0;
    } else if (key == "ignoreFORVobRotTarget") {
        camera.ignore_frame_rotation_target = as_int(v) != 0;
    } else if (key == "adaptToSurroundings") {
        camera.adapt = as_int(v) != 0;
    } else if (key == "easeToFirstKey") {
        camera.ease_first = as_int(v) != 0;
    } else if (key == "easeFromLastKey") {
        camera.ease_last = as_int(v) != 0;
    } else if (key == "totalTime") {
        camera.total_time = as_f32(v);
    } else if (key == "autoCamFocusVobName" && entry.type == ArchiveValueType::String) {
        camera.focus = as_string(v);
    } else if (key == "autoCamPlayerMovable") {
        camera.player_movable = as_int(v) != 0;
    } else if (key == "autoCamUntriggerOnLastKey") {
        camera.untrigger_last = as_int(v) != 0;
    } else if (key == "autoCamUntriggerOnLastKeyDelay") {
        camera.untrigger_delay = as_f32(v);
    } else if (key == "numPos") {
        camera.camera_count = int32_t(as_int(v));
    } else if (key == "numTargets") {
        camera.target_count = int32_t(as_int(v));
    }
}

void apply_camera_key_value(const ArchiveEntry& entry, CameraKeyInfo& frame) {
    const auto& v = entry.value;
    const std::string& key = entry.key;
    if (key == "time") {
        frame.time = as_f32(v);
    } else if (key == "angleRollDeg") {
        frame.roll = as_f32(v);
    } else if (key == "camFOVScale") {
        frame.fov_scale = as_f32(v);
    } else if (key == "motionType") {
        frame.motion = as_int(v);
    } else if (key == "motionTypeFOV") {
        frame.motion_fov = as_int(v);
    } else if (key == "motionTypeRoll") {
        frame.motion_roll = as_int(v);
    } else if (key == "motionTypeTimeScale") {
        frame.motion_time_scale = as_int(v);
    } else if (key == "tension") {
        frame.tension = as_f32(v);
    } else if (key == "camBias") {
        frame.bias = as_f32(v);
    } else if (key == "continuity") {
        frame.continuity = as_f32(v);
    } else if (key == "timeScale") {
        frame.time_scale = as_f32(v);
    } else if (key == "timeIsFixed") {
        frame.time_fixed = as_int(v) != 0;
    } else if (key == "originalPose" && v.size() >= 64) {
        std::memcpy(frame.pose.data(), v.data(), 64);
    }
}

void apply_decal_value(const ArchiveEntry& entry, DecalInfo& decal) {
    const auto& v = entry.value;
    if (entry.key == "decalDim" && v.size() >= 8) {
        std::memcpy(&decal.dimension, v.data(), 8);
    } else if (entry.key == "decalOffset" && v.size() >= 8) {
        std::memcpy(&decal.offset, v.data(), 8);
    } else if (entry.key == "decal2Sided" && v.size() == 4) {
        uint32_t value = 0;
        std::memcpy(&value, v.data(), 4);
        decal.two_sided = value != 0;
    } else if (entry.key == "decalAlphaFunc" && v.size() == 4) {
        std::memcpy(&decal.alpha_function, v.data(), 4);
    } else if (entry.key == "decalTexAniFPS" && v.size() == 4) {
        std::memcpy(&decal.animation_fps, v.data(), 4);
    } else if (entry.key == "decalAlphaWeight" && v.size() == 1) {
        decal.alpha_weight = std::to_integer<uint8_t>(v[0]);
    } else if (entry.key == "ignoreDayLight" && !v.empty()) {
        decal.ignore_daylight = std::to_integer<uint8_t>(v[0]) != 0;
    }
}

}

const char* mob_material_name(uint32_t material) {
    static const char* kNames[] = {"WOOD", "STONE", "METAL", "LEATHER", "CLAY", "GLAS"};
    return material < std::size(kNames) ? kNames[material] : "WOOD";
}

bool read_vob_tree(ArchiveReader& archive, std::vector<Vob>& vobs, std::string* error) {
    int depth = 0;
    bool in_decal = false;
    CameraKeyInfo* camera_key = nullptr;
    struct Frame {
        int32_t parent = -1;
        uint32_t remaining = 0;
    };
    std::vector<Frame> frames;
    int32_t last = -1;
    ArchiveEntry entry;
    while (archive.read_entry(entry)) {
        switch (entry.kind) {
            case ArchiveEntry::Kind::ObjectBegin:
                ++depth;
                if (depth == 1) {
                    while (!frames.empty() && frames.back().remaining == 0) frames.pop_back();
                    const int32_t parent = frames.empty() ? -1 : frames.back().parent;
                    if (!frames.empty()) --frames.back().remaining;
                    last = static_cast<int32_t>(vobs.size());
                    vobs.emplace_back();
                    vobs.back().parent = parent;
                    vobs.back().reference = !entry.object.class_name.empty() &&
                                            static_cast<unsigned char>(entry.object.class_name[0]) == 0xA7;
                    vobs.back().class_name = entry.object.class_name;
                    if (const TriggerKind kind = trigger_kind(entry.object.class_name); kind != TriggerKind::None) {
                        TriggerInfo& trigger = vobs.back().trigger.edit();
                        trigger.kind = kind;
                        if (kind == TriggerKind::Mover) {
                            trigger.filter = 1;
                            trigger.lerp = 1;
                            trigger.speed_type = 1;
                        }
                    }
                    vobs.back().light.present = entry.object.class_name.starts_with("zCVobLight");
                    vobs.back().sound.present = entry.object.class_name.starts_with("zCVobSound");
                    vobs.back().sound.daytime = entry.object.class_name.starts_with("zCVobSoundDaytime");
                    if (MobInfo mob; classify_mob(entry.object.class_name, mob), mob.present) vobs.back().mob.edit() = std::move(mob);
                    vobs.back().music.present = entry.object.class_name.starts_with("oCZoneMusic");
                    if (entry.object.class_name.starts_with("zCCSCamera")) vobs.back().camera.edit().present = true;
                } else if (depth == 2 && entry.object.class_name == "zCDecal" && !vobs.empty()) {
                    in_decal = true;
                    vobs.back().decal.present = true;
                } else if (depth == 2 && !vobs.empty() && vobs.back().camera->present &&
                           entry.object.class_name.starts_with("zCCamTrj_KeyFrame")) {
                    CameraTrajectoryInfo& camera = vobs.back().camera.edit();
                    const bool target = int32_t(camera.camera_keys.size()) >= camera.camera_count;
                    auto& keys = target ? camera.target_keys : camera.camera_keys;
                    keys.emplace_back();
                    camera_key = &keys.back();
                }
                break;
            case ArchiveEntry::Kind::ObjectEnd:
                if (depth == 0) {
                    return true;
                }
                if (depth == 2) {
                    in_decal = false;
                    camera_key = nullptr;
                }
                --depth;
                break;
            case ArchiveEntry::Kind::Value:
                if (depth == 0 && entry.key.starts_with("childs")) {
                    const uint32_t count = as_int(entry.value);
                    if (count > 0) frames.push_back(Frame{last, count});
                    break;
                }
                if (depth == 1) {
                    apply_value(entry, vobs.back());
                    if (vobs.back().trigger->kind != TriggerKind::None) apply_trigger_value(entry, vobs.back().trigger.edit());
                    if (vobs.back().class_name.starts_with("zCZone")) apply_zone_value(entry, vobs.back().zone);
                    if (vobs.back().light.present) apply_light_value(entry, vobs.back().light);
                    if (vobs.back().sound.present) apply_sound_value(entry, vobs.back().sound);
                    if (vobs.back().mob->present) apply_mob_value(entry, vobs.back().mob.edit());
                    if (vobs.back().music.present) apply_music_value(entry, vobs.back().music);
                    if (vobs.back().camera->present) apply_camera_value(entry, vobs.back().camera.edit());
                } else if (depth == 2 && in_decal) {
                    apply_decal_value(entry, vobs.back().decal);
                } else if (depth == 2 && camera_key) {
                    apply_camera_key_value(entry, *camera_key);
                }
                break;
        }
    }
    if (error) *error = "vob tree ended unexpectedly";
    return false;
}

bool parse_light_presets(std::span<const std::byte> data, std::vector<LightPreset>& presets, std::string* error) {
    auto archive = ArchiveReader::open(data, error);
    if (!archive) return false;
    ArchiveEntry entry;
    int depth = 0;
    while (archive->read_entry(entry)) {
        if (entry.kind == ArchiveEntry::Kind::ObjectBegin) {
            if (++depth == 1) {
                presets.emplace_back();
                presets.back().light.present = true;
            }
        } else if (entry.kind == ArchiveEntry::Kind::ObjectEnd) {
            --depth;
        } else if (depth == 1 && !presets.empty()) {
            if (entry.key == "presetName") {
                presets.back().name = to_upper_ascii(as_string(entry.value));
            } else {
                apply_light_value(entry, presets.back().light);
            }
        }
    }
    return true;
}

bool read_light_presets(const std::string& game_dir, std::vector<LightPreset>& presets, std::string* error) {
    std::string dir = game_dir;
    for (const char* part : {"_work", "Data", "Presets"}) {
        const auto child = find_child_ci(dir, part);
        if (!child) {
            if (error) *error = "no _work/Data/Presets folder";
            return false;
        }
        dir = *child;
    }
    const auto path = find_child_ci(dir, "LIGHTPRESETS.ZEN");
    if (!path) {
        if (error) *error = "no LIGHTPRESETS.ZEN";
        return false;
    }
    std::ifstream in(*path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return parse_light_presets(std::as_bytes(std::span(bytes)), presets, error);
}

}
