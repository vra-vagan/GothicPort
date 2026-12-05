#include "gp/hero_world.h"

#include <algorithm>
#include <cmath>

namespace gp {

ActorHeroWorld::ActorHeroWorld(std::shared_ptr<const HeroWorld> surface, std::shared_ptr<const ActorScene> actors,
                               size_t hero, float)
    : surface_(std::move(surface)), actors_(std::move(actors)), hero_(hero) {}

bool ActorHeroWorld::ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const {
    return surface_ && surface_->ground(from, max_drop, height, normal);
}

bool ActorHeroWorld::water(const Vec3& at, float& surface) const {
    return surface_ && surface_->water(at, surface);
}

bool ActorHeroWorld::blocked(const Vec3& from, const Vec3& to) const {
    return surface_ && surface_->blocked(from, to);
}

bool ActorHeroWorld::ray(const Vec3& from, const Vec3& to, bool water_hits, HeroRay& hit) const {
    return surface_ && surface_->ray(from, to, water_hits, hit);
}

bool ActorHeroWorld::ray_parts(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                               HeroRay& hit) const {
    return surface_ && surface_->ray_parts(from, to, water_hits, level, objects, hit);
}

void ActorHeroWorld::bodies(const Vec3& near, float reach, std::vector<CharBody>& out) const {
    out.clear();
    if (!actors_) return;
    for (size_t i = 0; i < actors_->actors.size(); ++i) {
        if (i == hero_) continue;
        const Actor& actor = actors_->actors[i];
        if (actor.hidden || actor.dead || actor.asset >= actors_->assets.size()) continue;
        const Vec3& p = actor.transform.position;
        if (std::fabs(p.x - near.x) > reach || std::fabs(p.z - near.z) > reach || std::fabs(p.y - near.y) > reach) continue;
        out.push_back(char_body(actors_->assets[actor.asset], actor));
    }
}

}
