#include "gp/face.h"

#include "gp/vfs.h"

#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDefaultHold = -2.0f;

}

FaceAnimator::FaceAnimator(std::shared_ptr<const MorphMesh> mesh) : mesh_(std::move(mesh)) {}

float FaceAnimator::random01() {
    seed_ = seed_ * 214013u + 2531011u;
    return float((seed_ >> 16) & 0x7FFF) / 32767.0f;
}

const MorphAnimation* FaceAnimator::find(const std::string& name) const {
    const std::string wanted = to_upper_ascii(name);
    for (const MorphAnimation& animation : mesh_->animations) {
        if (to_upper_ascii(animation.name) == wanted) return &animation;
    }
    return nullptr;
}

void FaceAnimator::start(const std::string& name, float intensity, float hold) { start(find(name), intensity, hold); }

void FaceAnimator::start(const MorphAnimation* animation, float intensity, float hold) {
    if (!animation) return;
    if (animation->flags & MorphAnimation::kReference) {
        reference_ = animation;
        return;
    }
    size_t at = active_.size();
    bool found = false;
    for (size_t i = 0; i < active_.size(); ++i) {
        Active& other = *active_[i];
        if (other.animation == animation) {
            if (other.state == 2) other.state = 0;
            found = true;
        } else if (other.animation->layer == animation->layer) {
            other.state = 2;
        } else if (animation->layer < other.animation->layer) {
            at = i;
            break;
        }
    }
    if (found) return;
    auto entry = std::make_unique<Active>(Active{animation, 0.0f, intensity, hold == kDefaultHold ? animation->duration : hold, 0,
                                                 MorphPlayer(*animation, seed_)});
    active_.insert(active_.begin() + long(at), std::move(entry));
}

void FaceAnimator::stop(const std::string& name) {
    const MorphAnimation* animation = find(name);
    for (auto& entry : active_) {
        if (entry->animation == animation) entry->state = 2;
    }
}

void FaceAnimator::add_random(const std::string& name, float min, float min_variation, float max, float max_variation,
                              float probability) {
    const MorphAnimation* animation = find(name);
    if (!animation) return;
    randoms_.push_back(Random{animation, max * 2000.0f, min, min_variation, max, max_variation, probability});
}

void FaceAnimator::advance(float milliseconds) {
    for (size_t i = 0; i < active_.size();) {
        Active& entry = *active_[i];
        if (entry.state == 0) {
            entry.weight += milliseconds * entry.animation->blend_in;
            if (entry.weight >= entry.target) {
                entry.weight = entry.target;
                entry.state = 1;
            }
        } else if (entry.state == 1) {
            if ((entry.animation->flags & MorphAnimation::kLoop) == 0) {
                if (entry.hold <= 0) {
                    entry.state = 2;
                } else {
                    entry.hold -= milliseconds;
                }
            }
        } else {
            entry.weight += milliseconds * entry.animation->blend_out;
            if (entry.weight <= 0) {
                active_.erase(active_.begin() + long(i));
                continue;
            }
        }
        entry.player.advance(milliseconds);
        ++i;
    }
    for (Random& random : randoms_) {
        random.timer -= milliseconds;
        if (random.timer >= 0) continue;
        start(random.animation, random01() * 0.4f + 0.6f, kDefaultHold);
        const float spread = random01() * 2.0f - 1.0f;
        random.timer = random01() < random.probability ? (spread * random.min_variation + random.min) * 1000.0f
                                                         : (spread * random.max_variation + random.max) * 1000.0f;
        break;
    }
}

void FaceAnimator::positions(std::vector<Vec3>& out) const {
    const std::vector<Vec3>& base = mesh_->positions;
    std::vector<Vec3> offset(base.size(), Vec3{0, 0, 0});
    for (const auto& pointer : active_) {
        const Active& entry = *pointer;
        const MorphAnimation& a = *entry.animation;
        float w = std::sin(entry.weight * kPi - kPi * 0.5f);
        w = std::sin((w + 1.0f) * 0.5f * kPi - kPi * 0.5f);
        w = (w + 1.0f) * 0.5f;
        const float keep = (a.flags & MorphAnimation::kShape) ? 1.0f : 1.0f - w;
        const size_t count = a.vertices.size();
        const uint32_t frame = a.frame_count > 1 ? entry.player.frame() : 0;
        const uint32_t next = a.frame_count > 1 ? entry.player.next_frame() : 0;
        const float f = a.frame_count > 1 ? entry.player.fraction() : 0.0f;
        for (size_t v = 0; v < count; ++v) {
            const uint32_t target = a.vertices[v];
            if (target >= offset.size()) continue;
            const Vec3& s0 = a.samples[size_t(frame) * count + v];
            const Vec3& s1 = a.samples[size_t(next) * count + v];
            const Vec3 sample{s0.x + (s1.x - s0.x) * f, s0.y + (s1.y - s0.y) * f, s0.z + (s1.z - s0.z) * f};
            Vec3& o = offset[target];
            o = Vec3{keep * o.x + w * sample.x, keep * o.y + w * sample.y, keep * o.z + w * sample.z};
        }
    }
    out.resize(base.size());
    for (size_t i = 0; i < base.size(); ++i) {
        out[i] = Vec3{base[i].x + offset[i].x, base[i].y + offset[i].y, base[i].z + offset[i].z};
    }
}

}
