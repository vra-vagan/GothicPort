#include "gp/flash.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kMainWidth = 50.0f;
constexpr float kBranchWidthBase = 20.0f;
constexpr float kBranchWidthMin = 3.0f;
constexpr uint8_t kBranchAlpha = 165;
constexpr float kBranchPerturbation = 0.4f;
constexpr int kRootDepth = 2;
constexpr float kMainPointsPerMeter = 8.0f;
constexpr float kFlickPointsPerMeter = 24.0f;
constexpr int kFlickPointLimit = 1024;
constexpr int kFlickBack = 7;
constexpr float kMainEndJitter = 100.0f;
constexpr float kFlickEndJitter = 20.0f;
constexpr float kBranchReach = 1.0f / 15.0f;

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(const Vec3& a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }

float octagonal_length(const Vec3& d) {
    float a = std::fabs(d.x);
    float b = std::fabs(d.y);
    float c = std::fabs(d.z);
    if (a < b) std::swap(a, b);
    if (a < c) std::swap(a, c);
    return a - a * 0.0625f + (b + c) * 0.25f + (b + c) * 0.125f;
}

int highest_bit(int value) {
    if (value < 1) return 0;
    int bit = 0;
    while ((value >> (bit + 1)) != 0) ++bit;
    return bit;
}

}

LightningFlash::LightningFlash(uint32_t seed) : seed_(seed) {}

float LightningFlash::uniform() {
    seed_ = seed_ * 214013u + 2531011u;
    return float((seed_ >> 16) & 0x7FFF) / 32768.0f;
}

int LightningFlash::rand_below(int n) {
    seed_ = seed_ * 214013u + 2531011u;
    return n > 0 ? int((seed_ >> 16) & 0x7FFF) % n : 0;
}

float LightningFlash::spread() {
    float sum = 0;
    for (int i = 0; i < 6; ++i) sum += uniform() - uniform();
    return sum / 6.0f;
}

void LightningFlash::create(const Vec3& start, const Vec3& end, float perturbation) {
    start_ = start;
    end_ = end;
    perturbation_ = perturbation;
    age_ = 0;
    last_ms_ = 0;
    generate();
}

void LightningFlash::update(float frame_ms, float now_ms) {
    age_ += frame_ms * 0.001f;
    if (now_ms - last_ms_ <= kFlashRegenerateMs) return;
    last_ms_ = now_ms;
    generate();
}

void LightningFlash::generate() {
    strips_.clear();
    bolt(start_, end_, 0.0f, true, kRootDepth);
    if (strips_.empty() || strips_.front().points.empty()) return;
    const std::vector<Vec3>& main = strips_.front().points;
    const Vec3 from = main[size_t(std::max(0, int(main.size()) - kFlickBack))];
    const Vec3 to{end_.x + uniform() * 2.0f * kFlickEndJitter - kFlickEndJitter,
                  end_.y + uniform() * 2.0f * kFlickEndJitter - kFlickEndJitter,
                  end_.z + uniform() * 2.0f * kFlickEndJitter - kFlickEndJitter};
    const int wanted = std::min(int(octagonal_length(sub(to, from)) / 1000.0f * kFlickPointsPerMeter), kFlickPointLimit);
    FlashStrip flick;
    flick.width = kMainWidth;
    flick.alpha = 255;
    lightning(flick, from, to, perturbation_, (size_t(1) << highest_bit(wanted)) + 1);
    strips_.push_back(std::move(flick));
}

void LightningFlash::bolt(const Vec3& from, const Vec3& to, float generation, bool root, int depth) {
    const float length = octagonal_length(sub(to, from));
    const size_t points = (size_t(1) << highest_bit(int(length / 1000.0f * kMainPointsPerMeter))) + 1;
    FlashStrip strip;
    strip.width = kMainWidth;
    strip.alpha = 255;
    float perturbation = perturbation_;
    if (!root) {
        if (depth < 2) return;
        strip.width = std::max(kBranchWidthBase / (generation * 3.0f), kBranchWidthMin);
        strip.alpha = kBranchAlpha;
        perturbation = kBranchPerturbation;
    }
    const Vec3 end{to.x + uniform() * 2.0f * kMainEndJitter - kMainEndJitter,
                   to.y + uniform() * 2.0f * kMainEndJitter - kMainEndJitter,
                   to.z + uniform() * 2.0f * kMainEndJitter - kMainEndJitter};
    lightning(strip, from, end, perturbation, points);
    const size_t index = strips_.size();
    strips_.push_back(std::move(strip));
    if (!root) return;
    const size_t count = strips_[index].points.size();
    const Vec3 d = sub(to, from);
    const float l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const Vec3 dir = l > 0 ? mul(d, 1.0f / l) : Vec3{};
    size_t last = 0;
    for (size_t i = 0; i + 1 < count; ++i) {
        last = last + 1 < count ? last + 1 : 0;
        const Vec3 base = strips_[index].points[last];
        Vec3 tip = add(base, mul(dir, length * kBranchReach));
        tip.x += float(rand_below(10) - 5);
        tip.y += float(rand_below(10) - 5);
        tip.z += float(rand_below(10) - 5);
        bolt(base, tip, generation + 1.0f, false, depth);
    }
}

void LightningFlash::lightning(FlashStrip& strip, const Vec3& from, const Vec3& to, float perturbation, size_t points) {
    strip.points.clear();
    strip.points.reserve(points);
    strip.points.push_back(from);
    int depth = 0;
    for (size_t segments = points - 1; segments > 1 && (segments & 1) == 0; segments >>= 1) ++depth;
    subdivide(strip.points, from, to, octagonal_length(sub(to, from)) * perturbation, depth);
}

void LightningFlash::subdivide(std::vector<Vec3>& out, const Vec3& from, const Vec3& to, float displacement, int depth) {
    if (depth == 0) {
        out.push_back(to);
        return;
    }
    Vec3 middle;
    middle.x = spread() * displacement + (from.x + to.x) * 0.5f;
    middle.y = spread() * displacement + (from.y + to.y) * 0.5f;
    middle.z = spread() * displacement + (from.z + to.z) * 0.5f;
    subdivide(out, from, middle, displacement * 0.5f, depth - 1);
    subdivide(out, middle, to, displacement * 0.5f, depth - 1);
}

}
