#include "gp/char_collision.h"

#include <algorithm>
#include <cmath>

namespace gp {
namespace {

constexpr float kSymmetry = 0.4f;
constexpr float kBodyScale = 1.2f;
constexpr float kContactGap = 3.0f;

constexpr float kFarContact = 60.0f;
constexpr int kNormalSteps = 32;
constexpr float kNormalDone = 0.01f;
constexpr float kNormalMinStep = 1e-6f;
constexpr float kNormalGrow = 1.6f;
constexpr float kNormalShrink = 0.35f;

Vec3 support(const CharBody& body, const Vec3& n, float& height) {
    const float s = std::sin(body.yaw);
    const float c = std::cos(body.yaw);
    const float lx = n.x * c - n.z * s;
    const float lz = n.x * s + n.z * c;
    const float px = body.radius_x * body.radius_x * lx;
    const float py = body.half_height * body.half_height * n.y;
    const float pz = body.radius_z * body.radius_z * lz;
    height = std::sqrt(std::max(px * lx + py * n.y + pz * lz, 1e-12f));
    const float k = 1.0f / height;
    return Vec3{(px * c + pz * s) * k, py * k, (pz * c - px * s) * k};
}

}

CharBody char_body(const ActorAsset& asset, const Actor& actor) {
    CharBody body;
    const Aabb& coll = asset.hierarchy.collision_bbox;
    const Aabb& box = coll.max.x >= coll.min.x ? coll : asset.hierarchy.bbox;
    const Vec3& s = actor.scale;
    const auto& r = actor.transform.rotation;
    body.yaw = std::atan2(r[2], r[8]);
    Vec3 offset{0, 0, 0};
    if (box.max.x >= box.min.x) {
        float rx = (box.max.x - box.min.x) * 0.5f * s.x;
        float rz = (box.max.z - box.min.z) * 0.5f * s.z;
        if (std::fabs(rx - rz) < kSymmetry * (rx + rz)) rx = rz = (rx + rz) * 0.5f;
        body.radius_x = std::max(rx * kBodyScale, 1.0f);
        body.radius_z = std::max(rz * kBodyScale, 1.0f);
        body.half_height = std::max((box.max.y - box.min.y) * 0.5f * s.y * kBodyScale, 1.0f);
        const float cx = (box.max.x + box.min.x) * 0.5f * s.x;
        const float cz = (box.max.z + box.min.z) * 0.5f * s.z;
        offset = Vec3{r[0] * cx + r[2] * cz, (asset.stand_root.y + (box.max.y + box.min.y) * 0.5f) * s.y,
                      r[6] * cx + r[8] * cz};
    } else {
        offset = Vec3{0, body.half_height, 0};
    }
    const Vec3& p = actor.transform.position;
    body.center = Vec3{p.x + offset.x, p.y + offset.y, p.z + offset.z};
    return body;
}

CharBody char_body_moved(const CharBody& body, const Vec3& from, const Vec3& to) {
    CharBody moved = body;
    moved.center = Vec3{body.center.x + to.x - from.x, body.center.y + to.y - from.y, body.center.z + to.z - from.z};
    return moved;
}

bool char_contact(const CharBody& a, const CharBody& b, Vec3& normal, float& gap) {
    const Vec3 d{b.center.x - a.center.x, b.center.y - a.center.y, b.center.z - a.center.z};
    const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    normal = length > 1e-3f ? Vec3{d.x / length, d.y / length, d.z / length} : Vec3{0, 1, 0};
    const float reach = std::max({a.radius_x, a.radius_z, a.half_height}) + std::max({b.radius_x, b.radius_z, b.half_height});
    if (length - reach > kFarContact) {
        gap = length - reach;
        return false;
    }
    Vec3 w;
    auto separation = [&](const Vec3& n) {
        float ha = 0;
        float hb = 0;
        const Vec3 sa = support(a, n, ha);
        const Vec3 sb = support(b, n, hb);
        w = Vec3{d.x - sa.x - sb.x, d.y - sa.y - sb.y, d.z - sa.z - sb.z};
        return d.x * n.x + d.y * n.y + d.z * n.z - ha - hb;
    };
    gap = separation(normal);
    float step = 1.0f / (length + reach);
    for (int i = 0; i < kNormalSteps; ++i) {
        const Vec3 g{w.x - normal.x * gap, w.y - normal.y * gap, w.z - normal.z * gap};
        if (g.x * g.x + g.y * g.y + g.z * g.z < kNormalDone || step < kNormalMinStep) break;
        const Vec3 m{normal.x + g.x * step, normal.y + g.y * step, normal.z + g.z * step};
        const float l = 1.0f / std::sqrt(m.x * m.x + m.y * m.y + m.z * m.z);
        const Vec3 next{m.x * l, m.y * l, m.z * l};
        const Vec3 kept = w;
        const float better = separation(next);
        if (better > gap) {
            gap = better;
            normal = next;
            step *= kNormalGrow;
        } else {
            w = kept;
            step *= kNormalShrink;
        }
    }
    return gap < 0;
}

Vec3 char_slide(const Vec3& n, float gap, const Vec3& m) {
    const float mm = m.x * m.x + m.y * m.y + m.z * m.z;
    float g = gap - kContactGap;
    if (g > 0) g = std::min(g * 0.5f, std::sqrt(mm));
    const Vec3 base{n.x * g, n.y * g, n.z * g};
    const float along = m.x * n.x + m.y * n.y + m.z * n.z;
    const Vec3 t{m.x - n.x * along, m.y - n.y * along, m.z - n.z * along};
    const float tt = t.x * t.x + t.y * t.y + t.z * t.z;
    Vec3 r = base;
    if (tt > 0.01f * mm && mm - g * g > 0) {
        const float k = std::sqrt((mm - g * g) / tt);
        r = Vec3{t.x * k + base.x, t.y * k + base.y, t.z * k + base.z};
    }
    if (r.y < 0) {
        if (n.y > 0) {
            const float h = std::sqrt(n.x * n.x + n.z * n.z);
            if (h > 0.1f) {
                const Vec3 nh{n.x / h, 0, n.z / h};
                const float dn = nh.x * n.x + nh.z * n.z;
                const float k = n.y * r.y / dn;
                r.x += nh.x * k;
                r.z += nh.z * k;
                r.y = 0;
            }
        } else {
            r.y = 0;
        }
    }
    return r;
}

}
