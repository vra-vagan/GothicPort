#include "gp/cutscene_camera.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kDefaultDuration = 10.0f;
constexpr float kEaseTime = 1.0f;
constexpr float kTimeNudge = 0.0001f;
constexpr float kCameraSphereDiameter = 40.0f;
constexpr float kWallDistanceShare = 0.51f;
constexpr int kAdaptedKeysPerTick = 3;
constexpr float kHeadingEpsilon = 1e-6f;
constexpr uint32_t kFrameObject = 1;
constexpr uint32_t kLerpPath = 1;
constexpr uint32_t kLerpIgnoreRoll = 2;
constexpr uint32_t kLerpRotationSamples = 3;
constexpr uint32_t kMotionSmooth = 1;
constexpr uint32_t kMotionStep = 3;
constexpr uint32_t kMotionSlow = 4;
constexpr uint32_t kLoopRestart = 1;
constexpr uint32_t kLoopPingPong = 2;
constexpr int kSourceTarget = 1;
constexpr int kSourceCamera = 2;
constexpr std::array<float, 5> kGaussPoints{0.046910077f, 0.23076534f, 0.5f, 0.76923466f, 0.95308992f};
constexpr std::array<float, 5> kGaussWeights{0.11846344f, 0.23931433f, 0.28444445f, 0.23931433f, 0.11846344f};

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scale(const Vec3& a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float norm(const Vec3& a) { return std::sqrt(dot(a, a)); }

Vec3 normalized(const Vec3& a) {
    const float l = norm(a);
    return l > 0 ? scale(a, 1.0f / l) : a;
}

float curve(uint32_t motion, float t) {
    if (motion == kMotionStep || motion == kMotionSlow) return (std::sin(t * kPi - kPi * 0.5f) + 1.0f) * 0.5f;
    return t;
}

Transform transform_of_pose(const std::array<float, 16>& m) {
    Transform t;
    t.rotation = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]};
    t.position = Vec3{m[3], m[7], m[11]};
    return t;
}

Transform multiply(const Transform& a, const Transform& b) {
    Transform r;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            float sum = 0;
            for (int k = 0; k < 3; ++k) sum += a.rotation[size_t(row * 3 + k)] * b.rotation[size_t(k * 3 + col)];
            r.rotation[size_t(row * 3 + col)] = sum;
        }
    }
    r.position = a.apply(b.position);
    return r;
}

Transform inverse(const Transform& t) {
    Transform r;
    const auto& m = t.rotation;
    r.rotation = {m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]};
    const Vec3 p = t.position;
    r.position = Vec3{-(r.rotation[0] * p.x + r.rotation[1] * p.y + r.rotation[2] * p.z),
                      -(r.rotation[3] * p.x + r.rotation[4] * p.y + r.rotation[5] * p.z),
                      -(r.rotation[6] * p.x + r.rotation[7] * p.y + r.rotation[8] * p.z)};
    return r;
}

std::array<float, 4> quaternion_of(const std::array<float, 9>& m) {
    const float trace = m[0] + m[4] + m[8];
    std::array<float, 4> q{};
    if (trace > 0) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s, 0.25f * s};
    } else if (m[0] > m[4] && m[0] > m[8]) {
        const float s = std::sqrt(1.0f + m[0] - m[4] - m[8]) * 2.0f;
        q = {0.25f * s, (m[1] + m[3]) / s, (m[2] + m[6]) / s, (m[7] - m[5]) / s};
    } else if (m[4] > m[8]) {
        const float s = std::sqrt(1.0f + m[4] - m[0] - m[8]) * 2.0f;
        q = {(m[1] + m[3]) / s, 0.25f * s, (m[5] + m[7]) / s, (m[2] - m[6]) / s};
    } else {
        const float s = std::sqrt(1.0f + m[8] - m[0] - m[4]) * 2.0f;
        q = {(m[2] + m[6]) / s, (m[5] + m[7]) / s, 0.25f * s, (m[3] - m[1]) / s};
    }
    return q;
}

std::array<float, 9> matrix_of(const std::array<float, 4>& q) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
            2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
            2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
}

std::array<float, 4> slerp(const std::array<float, 4>& a, const std::array<float, 4>& b, float t) {
    const float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const float angle = std::acos(std::clamp(std::fabs(d), 0.0f, 1.0f));
    const float s = std::sin(angle);
    if (s < 0.001f) return a;
    const float wa = std::sin((1.0f - t) * angle) / s;
    const float wb = std::sin(t * angle) / s * (d < 0 ? -1.0f : 1.0f);
    return {a[0] * wa + b[0] * wb, a[1] * wa + b[1] * wb, a[2] * wa + b[2] * wb, a[3] * wa + b[3] * wb};
}

Transform heading(const Vec3& position, const Vec3& at) {
    Vec3 up = sub(Vec3{0, 1, 0}, scale(at, at.y));
    float l = norm(up);
    if (l < kHeadingEpsilon) {
        up = sub(Vec3{1, 0, 0}, scale(at, at.x));
        l = norm(up);
        if (l < kHeadingEpsilon) {
            up = sub(Vec3{0, 0, 1}, scale(at, at.z));
            l = norm(up);
        }
    }
    Transform t;
    t.position = position;
    if (l <= kHeadingEpsilon) return t;
    up = scale(up, 1.0f / l);
    const Vec3 right = normalized(Vec3{up.y * at.z - up.z * at.y, up.z * at.x - up.x * at.z, up.x * at.y - up.y * at.x});
    t.rotation = {right.x, up.x, at.x, right.y, up.y, at.y, right.z, up.z, at.z};
    return t;
}

void roll_about_view(Transform& t, float degrees) {
    const float s = std::sin(-degrees * kDegrees);
    const float c = std::cos(-degrees * kDegrees);
    for (int row = 0; row < 3; ++row) {
        float& x = t.rotation[size_t(row * 3)];
        float& y = t.rotation[size_t(row * 3 + 1)];
        const float first = x;
        x = first * c - s * y;
        y = first * s + c * y;
    }
}

SplineKey spline_key(const Transform& pose, float time, const CameraKeyInfo* info) {
    SplineKey k;
    k.time = time;
    k.position = pose.position;
    k.rotation = quaternion_of(pose.rotation);
    if (info) {
        k.tension = info->tension;
        k.continuity = info->continuity;
        k.bias = info->bias;
    }
    return k;
}

void key_span(const std::vector<CameraKeyInfo*>& keys, float time, float total, int& previous, int& next, int& act) {
    const int count = int(keys.size());
    act = 0;
    while (act < count) {
        const float t = keys[size_t(act)]->time;
        if (time < t || t == total) {
            --act;
            break;
        }
        if (t == time) break;
        ++act;
    }
    if (act == count) act -= 2;
    if (act < 0) act = 0;
    previous = act;
    while (previous > 0) {
        const uint32_t m = keys[size_t(previous)]->motion;
        if (m != 0 && m != kMotionSmooth) break;
        --previous;
    }
    next = act + 1;
    while (next < count - 1) {
        const uint32_t m = keys[size_t(next)]->motion;
        if (m != 0 && m != kMotionSmooth) break;
        ++next;
    }
}

float ratio(float value, float from, float to) {
    const float span = to - from;
    return span != 0 ? (value - from) / span : 0.0f;
}

}

void KbSpline::clear() {
    keys_.clear();
    segments_.clear();
    lengths_.clear();
}

void KbSpline::build(std::vector<SplineKey> keys) {
    clear();
    if (keys.size() == 2) keys.insert(keys.begin(), keys.front());
    if (keys.size() == 3) keys.push_back(keys.back());
    if (keys.size() < 4) return;
    keys_ = std::move(keys);
    const size_t count = keys_.size() - 3;
    segments_.resize(count);
    for (size_t j = 0; j < count; ++j) {
        const SplineKey& k0 = keys_[j];
        const SplineKey& k1 = keys_[j + 1];
        const SplineKey& k2 = keys_[j + 2];
        const SplineKey& k3 = keys_[j + 3];
        const Vec3 delta = sub(k2.position, k1.position);
        const float out_span = k2.time - k0.time;
        const float out_adjust = out_span != 0 ? 2.0f * (k2.time - k1.time) / out_span : 0.0f;
        const float out_a = (1.0f - k1.tension) * (1.0f + k1.continuity) * (1.0f + k1.bias) * 0.5f * out_adjust;
        const float out_b = (1.0f - k1.tension) * (1.0f - k1.continuity) * (1.0f - k1.bias) * 0.5f * out_adjust;
        const Vec3 source = add(scale(sub(k1.position, k0.position), out_a), scale(delta, out_b));
        const float in_span = k3.time - k1.time;
        const float in_adjust = in_span != 0 ? 2.0f * (k2.time - k1.time) / in_span : 0.0f;
        const float in_a = (1.0f - k2.tension) * (1.0f - k2.continuity) * (1.0f + k2.bias) * 0.5f * in_adjust;
        const float in_b = (1.0f - k2.tension) * (1.0f + k2.continuity) * (1.0f - k2.bias) * 0.5f * in_adjust;
        const Vec3 destination = add(scale(delta, in_a), scale(sub(k3.position, k2.position), in_b));
        Segment& s = segments_[j];
        s.a = k1.position;
        s.b = source;
        s.c = sub(sub(scale(delta, 3.0f), scale(source, 2.0f)), destination);
        s.d = add(add(scale(delta, -2.0f), source), destination);
        s.start = k1.time;
        s.end = k2.time;
        s.span = s.end - s.start;
    }
    lengths_.assign(count + 1, 0.0f);
    for (size_t j = 0; j < count; ++j) {
        const Segment& s = segments_[j];
        float sum = 0;
        for (size_t g = 0; g < kGaussPoints.size(); ++g) {
            const float u = kGaussPoints[g];
            sum += norm(add(add(s.b, scale(s.c, 2.0f * u)), scale(s.d, 3.0f * u * u))) * kGaussWeights[g];
        }
        lengths_[j + 1] = lengths_[j] + sum;
    }
}

void KbSpline::locate(float time, size_t& index, float& u) const {
    if (time <= segments_.front().start) {
        index = 0;
        u = 0;
        return;
    }
    if (segments_.back().end <= time) {
        index = segments_.size() - 1;
        u = 1;
        return;
    }
    index = 0;
    while (index < segments_.size() && !(time < segments_[index].end)) ++index;
    index = std::min(index, segments_.size() - 1);
    const Segment& s = segments_[index];
    u = s.span != 0 ? (time - s.start) / s.span : 0.0f;
}

Transform KbSpline::pose(float time, uint32_t lerp) const {
    Transform out;
    if (segments_.empty()) return out;
    time = std::clamp(time, 0.0f, segments_.back().end);
    size_t index = 0;
    float u = 0;
    locate(time, index, u);
    u = std::clamp(u, 0.0f, 1.0f);
    const Segment& s = segments_[index];
    const Vec3 position = add(s.a, scale(add(s.b, scale(add(s.c, scale(s.d, u)), u)), u));
    if (lerp == kLerpRotationSamples) {
        std::array<float, 4> q = keys_.back().rotation;
        for (size_t k = 0; k < keys_.size(); ++k) {
            if (keys_[k].time == time) {
                q = keys_[k].rotation;
                break;
            }
            if (time < keys_[k].time) {
                const SplineKey& a = keys_[k > 0 ? k - 1 : 0];
                const SplineKey& b = keys_[k];
                q = slerp(a.rotation, b.rotation, ratio(time, a.time, b.time));
                break;
            }
        }
        out.rotation = matrix_of(q);
        out.position = position;
        return out;
    }
    Vec3 direction = add(s.b, scale(add(scale(s.c, 2.0f), scale(s.d, 3.0f * u)), u));
    if (lerp == kLerpIgnoreRoll) direction.y = 0;
    return heading(position, normalized(direction));
}

float KbSpline::length(float time) const {
    if (segments_.empty()) return 0;
    size_t index = 0;
    float u = 0;
    locate(time, index, u);
    const Segment& s = segments_[index];
    float sum = 0;
    for (size_t g = 0; g < kGaussPoints.size(); ++g) {
        const float x = kGaussPoints[g] * u;
        sum += norm(add(add(s.b, scale(s.c, 2.0f * x)), scale(s.d, 3.0f * x * x))) * kGaussWeights[g];
    }
    return sum * u + lengths_[index];
}

void CutsceneCameras::build(const std::vector<Vob>& vobs, bool gothic1) {
    cameras_.clear();
    index_.assign(vobs.size(), -1);
    current_ = -1;
    gothic1_ = gothic1;
    for (size_t v = 0; v < vobs.size(); ++v) {
        const Vob& vob = vobs[v];
        if (vob.reference || !vob.camera->present) continue;
        Camera c;
        c.vob = int32_t(v);
        c.own = vob.transform;
        c.info = *vob.camera;
        c.total = vob.camera->total_time;
        for (const CameraKeyInfo& info : vob.camera->camera_keys) {
            const Transform pose = transform_of_pose(info.pose);
            c.keys.push_back(Key{info, pose, pose, false});
        }
        for (const CameraKeyInfo& info : vob.camera->target_keys) {
            const Transform pose = transform_of_pose(info.pose);
            c.targets.push_back(Key{info, pose, pose, false});
        }
        index_[v] = int32_t(cameras_.size());
        cameras_.push_back(std::move(c));
    }
}

bool CutsceneCameras::is_camera(int32_t vob) const {
    return vob >= 0 && size_t(vob) < index_.size() && index_[size_t(vob)] >= 0;
}

CutsceneCameras::Camera* CutsceneCameras::camera_of(int32_t vob) {
    if (!is_camera(vob)) return nullptr;
    return &cameras_[size_t(index_[size_t(vob)])];
}

bool CutsceneCameras::reference(const Camera& c, Transform& out) const {
    if (c.reference_vob < 0 && c.reference_actor < 0) {
        out = c.own;
        return true;
    }
    return lookup_.transform_of && lookup_.transform_of(c.reference_vob, c.reference_actor, out);
}

Transform CutsceneCameras::to_world(const Camera& c, const Transform& local, bool ignore_rotation) const {
    Transform frame;
    if (!reference(c, frame)) return local;
    if (ignore_rotation) {
        const Vec3 position = frame.position;
        frame = c.reference_start;
        frame.position = position;
    }
    return multiply(frame, local);
}

bool CutsceneCameras::correct_pose(const Camera& c, Transform& pose) const {
    if (!c.referenced || (c.reference_vob < 0 && c.reference_actor < 0) || !lookup_.trace) return false;
    Transform frame;
    if (!reference(c, frame)) return false;
    const Vec3 ray = sub(pose.position, frame.position);
    Vec3 hit;
    if (!lookup_.trace(frame.position, pose.position, hit)) return false;
    const Vec3 back = scale(normalized(ray), kCameraSphereDiameter * kWallDistanceShare);
    pose.position = sub(hit, back);
    return true;
}

bool CutsceneCameras::reset_adjusted_keys(Camera& c) const {
    bool changed = false;
    for (Key& key : c.keys) {
        if (!key.adjusted) continue;
        Transform world = to_world(c, key.original, c.info.ignore_frame_rotation_camera);
        if (correct_pose(c, world)) continue;
        key.adjusted = false;
        key.local = key.original;
        changed = true;
    }
    return changed;
}

void CutsceneCameras::recalc_trajectories(Camera& c) {
    bool changed = reset_adjusted_keys(c);
    if (c.info.camera_frame == kFrameObject) {
        int checked = 0;
        Transform frame;
        for (Key& key : c.keys) {
            if (key.info.time < c.time) continue;
            if (checked++ >= kAdaptedKeysPerTick) break;
            Transform world = to_world(c, key.local, c.info.ignore_frame_rotation_camera);
            if (!correct_pose(c, world) || !reference(c, frame)) continue;
            key.adjusted = true;
            key.local = multiply(inverse(frame), world);
            changed = true;
        }
    }
    if (!changed) return;
    c.camera_spline.clear();
    c.target_spline.clear();
    prepare(c);
}

void CutsceneCameras::trigger(int32_t vob, int32_t other_vob, int32_t other_actor, int32_t instigator_vob,
                              int32_t instigator_actor) {
    Camera* found = camera_of(vob);
    if (!found) return;
    if (trigger_hook_) trigger_hook_(vob, true);
    Camera& c = *found;
    if (c.started && !gothic1_) return;
    int32_t ref_vob = instigator_vob;
    int32_t ref_actor = instigator_actor;
    if (!c.info.focus.empty()) {
        int32_t named = -1;
        ref_vob = -1;
        ref_actor = -1;
        std::string upper = c.info.focus;
        for (char& ch : upper) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        if (upper == "_PLAYER" && lookup_.player) {
            lookup_.player(ref_actor);
        } else if (lookup_.vob_by_name && lookup_.vob_by_name(upper, named)) {
            ref_vob = named;
        }
        if (ref_vob < 0 && ref_actor < 0) {
            ref_vob = other_vob;
            ref_actor = other_actor;
        }
    }
    if (c.info.camera_frame == kFrameObject || c.info.target_frame == kFrameObject) {
        c.reference_vob = ref_vob;
        c.reference_actor = ref_actor;
        c.referenced = true;
    }
    if (c.info.camera_frame != kFrameObject && c.keys.empty()) {
        Key key;
        key.local = Transform{};
        c.keys.push_back(key);
        prepare(c);
    }
    if (c.info.target_frame != kFrameObject && c.targets.empty()) {
        Key key;
        Transform at = c.own;
        if ((ref_vob >= 0 || ref_actor >= 0) && lookup_.transform_of) lookup_.transform_of(ref_vob, ref_actor, at);
        key.local = at;
        key.original = at;
        c.targets.push_back(key);
        prepare(c);
    }
    play(c);
    c.started = true;
}

void CutsceneCameras::untrigger(int32_t vob) {
    Camera* c = camera_of(vob);
    if (!c) return;
    if (trigger_hook_) trigger_hook_(vob, false);
    stop(*c);
    c->started = false;
}

void CutsceneCameras::play(Camera& c) {
    const int32_t self = index_[size_t(c.vob)];
    if (current_ >= 0 && current_ != self) stop(cameras_[size_t(current_)]);
    if (c.playing) {
        c.time = 0;
        current_ = self;
        return;
    }
    current_ = self;
    saved_motion_ = motion_;
    const float old_total = c.total;
    c.time = 0;
    if (c.total == -1.0f) c.total = kDefaultDuration;
    c.playing = true;
    c.direction = 1;
    Transform frame;
    if (reference(c, frame)) c.reference_start = frame;
    initialize(c);
    if (old_total != c.total) {
        c.camera_spline.clear();
        c.target_spline.clear();
    }
    prepare(c);
}

void CutsceneCameras::stop(Camera& c) {
    const int32_t self = c.vob >= 0 ? index_[size_t(c.vob)] : -1;
    if (c.playing && c.info.ease_first && !c.ease_failed && !c.keys.empty()) {
        c.keys.erase(c.keys.begin());
        prepare(c);
        c.total -= kEaseTime;
    }
    if (c.playing) motion_ = saved_motion_;
    c.playing = false;
    c.posed = false;
    if (current_ == self) current_ = -1;
}

void CutsceneCameras::initialize(Camera& c) {
    if (!c.info.ease_first || c.keys.empty()) return;
    const Transform first = to_world(c, c.keys.front().local, false);
    if (lookup_.blocked && lookup_.blocked(first.position, game_.position)) {
        c.ease_failed = true;
        return;
    }
    Transform ease;
    ease.position = game_.position;
    ease.rotation = game_.rotation;
    if (c.info.lerp != kLerpRotationSamples && !c.targets.empty()) {
        const Transform target = to_world(c, c.targets.front().local, false);
        Transform turned = heading(first.position, normalized(sub(target.position, first.position)));
        Transform frame;
        c.keys.front().local = c.info.camera_frame == kFrameObject && reference(c, frame) ? multiply(inverse(frame), turned) : turned;
        c.keys.front().original = c.keys.front().local;
    }
    for (Key& key : c.keys) key.info.time += kEaseTime;
    c.total += kEaseTime;
    Key key;
    key.info.time = 0;
    key.info.motion = kMotionSlow;
    key.info.motion_fov = kMotionSlow;
    key.info.motion_roll = kMotionSlow;
    key.info.motion_time_scale = kMotionSlow;
    Transform frame;
    key.local = c.info.camera_frame == kFrameObject && reference(c, frame) ? multiply(inverse(frame), ease) : ease;
    key.original = key.local;
    c.keys.insert(c.keys.begin(), key);
    c.auto_times = false;
    prepare(c);
    c.auto_times = true;
    c.ease_failed = false;
}

void CutsceneCameras::auto_key_times(const Camera& c, std::vector<Key>& keys) const {
    if (!c.auto_times || keys.empty()) return;
    if (keys.size() == 1) {
        keys.front().info.time = 0;
        return;
    }
    bool flagged = false;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i].info.time == -1.0f || (i > 0 && keys[i].info.time < keys[i - 1].info.time)) {
            flagged = true;
            break;
        }
    }
    const size_t count = keys.size();
    const float last = keys.back().info.time;
    if (last != c.total && !flagged && last != 0) {
        for (Key& key : keys) key.info.time *= c.total / last;
    } else if (last == c.total || !flagged) {
        std::vector<SplineKey> path;
        path.push_back(spline_key(keys.front().local, 0, nullptr));
        for (size_t i = 0; i < count; ++i) path.push_back(spline_key(keys[i].local, float(i), nullptr));
        path.push_back(spline_key(keys.back().local, float(count) - 1.0f, nullptr));
        KbSpline spline;
        spline.build(std::move(path));
        const float total_length = spline.total_length();
        if (total_length == 0) {
            for (size_t i = 0; i < count; ++i) keys[i].info.time = float(i) / float(count) * c.total;
        } else {
            for (size_t i = 0; i < count; ++i) {
                if (last != -1.0f && keys[i].info.time_fixed) continue;
                keys[i].info.time = spline.length(float(i)) * c.total / total_length;
            }
        }
    } else {
        for (size_t i = 0; i < count; ++i) keys[i].info.time = float(i) / float(count) * c.total;
    }
    for (size_t i = 1; i < count; ++i) {
        if (keys[i].info.time == keys[i - 1].info.time) keys[i].info.time += kTimeNudge;
    }
}

void CutsceneCameras::prepare(Camera& c) {
    for (const Key& key : c.keys) {
        if (key.info.fov_scale != 1.0f) c.fov_source = kSourceCamera;
        if (key.info.roll != 0.0f) c.roll_source = kSourceCamera;
        if (key.info.time_scale != 1.0f) c.time_scale_source = kSourceCamera;
    }
    for (const Key& key : c.targets) {
        if (key.info.fov_scale != 1.0f) c.fov_source = kSourceTarget;
        if (key.info.roll != 0.0f) c.roll_source = kSourceTarget;
        if (key.info.time_scale != 1.0f) c.time_scale_source = kSourceTarget;
    }
    auto_key_times(c, c.keys);
    auto_key_times(c, c.targets);
    auto build = [](const std::vector<Key>& keys, KbSpline& spline) {
        spline.clear();
        if (keys.size() < 2) return;
        std::vector<SplineKey> path;
        path.push_back(spline_key(keys.front().local, keys.front().info.time, &keys.front().info));
        for (const Key& key : keys) path.push_back(spline_key(key.local, key.info.time, &key.info));
        path.push_back(spline_key(keys.back().local, keys.back().info.time, &keys.back().info));
        spline.build(std::move(path));
    };
    build(c.keys, c.camera_spline);
    build(c.targets, c.target_spline);
}

void CutsceneCameras::update(float seconds) {
    if (current_ < 0 || size_t(current_) >= cameras_.size()) return;
    tick(cameras_[size_t(current_)], seconds);
}

void CutsceneCameras::tick(Camera& c, float seconds) {
    if (!c.playing || c.keys.empty()) return;
    if (c.info.adapt) recalc_trajectories(c);
    c.time += c.speed * c.direction * (motion_ > 0 ? seconds / motion_ : seconds);
    if (c.time <= c.total) {
        if (c.time < 0) {
            c.direction = 1;
            c.time = 0;
        }
    } else {
        if (c.started && c.info.untrigger_last) {
            c.untrigger_wait += seconds;
            if (c.info.untrigger_delay <= c.untrigger_wait) {
                c.untrigger_wait = 0;
                untrigger(c.vob);
                return;
            }
        }
        if (c.info.loop == kLoopRestart) {
            c.time = 0;
        } else if (c.info.loop == kLoopPingPong) {
            c.time = c.total;
            c.direction = -1;
        } else {
            c.time = c.total;
        }
    }
    std::vector<CameraKeyInfo*> keys;
    for (Key& key : c.keys) keys.push_back(&key.info);
    Transform pose = c.keys.front().local;
    float fov = 1;
    float roll = 0;
    float time_scale = 1;
    bool eased = false;
    if (c.keys.size() > 1 && !c.camera_spline.empty()) {
        int previous = 0, next = 0, act = 0;
        key_span(keys, c.time, c.total, previous, next, act);
        const float from = keys[size_t(previous)]->time;
        const float span = keys[size_t(next)]->time - from;
        const float shaped = std::min(curve(keys[size_t(previous)]->motion, span != 0 ? (c.time - from) / span : 0.0f), 1.0f);
        const float spline_time = span * shaped + from;
        uint32_t lerp = c.info.lerp;
        if (c.info.ease_first && !c.ease_failed && spline_time < keys[1]->time) {
            lerp = kLerpRotationSamples;
            eased = true;
        }
        pose = c.camera_spline.pose(spline_time, lerp);
        const size_t a = size_t(act);
        const size_t b = std::min(a + 1, keys.size() - 1);
        const float local = ratio(c.time, keys[a]->time, keys[b]->time);
        if (c.fov_source == kSourceCamera) {
            const float g = std::min(curve(keys[a]->motion_fov, local), 1.0f);
            fov = (keys[b]->fov_scale - keys[a]->fov_scale) * g + keys[a]->fov_scale;
        }
        if (c.roll_source == kSourceCamera) {
            const float g = std::min(curve(keys[a]->motion_roll, local), 1.0f);
            roll = (keys[b]->roll - keys[a]->roll) * g + keys[a]->roll;
        }
        if (c.time_scale_source == kSourceCamera) {
            const float g = std::min(curve(keys[a]->motion_roll, local), 1.0f);
            time_scale = (keys[b]->time_scale - keys[a]->time_scale) * g + keys[a]->time_scale;
        }
    }
    if (c.info.camera_frame == kFrameObject && c.referenced) pose = to_world(c, pose, c.info.ignore_frame_rotation_camera);
    if (!eased && !c.targets.empty()) {
        Transform target = c.targets.front().local;
        if (c.targets.size() > 1 && !c.target_spline.empty()) {
            std::vector<CameraKeyInfo*> targets;
            for (Key& key : c.targets) targets.push_back(&key.info);
            const float offset = c.info.ease_first && !c.ease_failed ? kEaseTime : 0.0f;
            const float time = c.time - offset;
            int previous = 0, next = 0, act = 0;
            key_span(targets, time, c.total, previous, next, act);
            const float from = targets[size_t(previous)]->time;
            const float span = targets[size_t(next)]->time - from;
            const float shaped = std::min(curve(targets[size_t(previous)]->motion, span != 0 ? (time - from) / span : 0.0f), 1.0f);
            target = c.target_spline.pose(shaped * span + from, kLerpPath);
            const size_t a = size_t(act);
            const size_t b = std::min(a + 1, targets.size() - 1);
            const float local = ratio(time, targets[a]->time, targets[b]->time);
            if (c.fov_source == kSourceTarget) {
                const float g = std::min(curve(targets[a]->motion_fov, local), 1.0f);
                fov = (targets[b]->fov_scale - targets[a]->fov_scale) * g + targets[a]->fov_scale;
            }
            if (c.roll_source == kSourceTarget) {
                const float g = std::min(curve(targets[a]->motion_roll, local), 1.0f);
                roll = (targets[b]->roll - targets[a]->roll) * g + targets[a]->roll;
            }
            if (c.time_scale_source == kSourceTarget) {
                const float g = std::min(curve(targets[a]->motion_time_scale, local), 1.0f);
                time_scale = (targets[b]->time_scale - targets[a]->time_scale) * g + targets[a]->time_scale;
            }
        }
        if (c.info.target_frame == kFrameObject && c.referenced) {
            target = to_world(c, target, c.info.ignore_frame_rotation_target);
        }
        pose = heading(pose.position, normalized(sub(target.position, pose.position)));
    }
    if (c.info.adapt && correct_pose(c, pose)) {
        c.camera_spline.clear();
        c.target_spline.clear();
        prepare(c);
    }
    roll_about_view(pose, roll);
    c.pose.position = pose.position;
    c.pose.rotation = pose.rotation;
    c.pose.fov_scale = fov;
    c.pose.time_scale = time_scale;
    c.pose.player_movable = c.info.player_movable;
    c.posed = true;
    motion_ = saved_motion_ * time_scale;
}

bool CutsceneCameras::active(CameraPose& pose) const {
    if (current_ < 0 || size_t(current_) >= cameras_.size()) return false;
    const Camera& c = cameras_[size_t(current_)];
    if (!c.playing || !c.posed) return false;
    pose = c.pose;
    return true;
}

}
