#pragma once

#include "gp/actor.h"
#include "gp/hero.h"

#include <memory>

namespace gp {

class ActorHeroWorld final : public HeroWorld {
public:
    ActorHeroWorld(std::shared_ptr<const HeroWorld> surface, std::shared_ptr<const ActorScene> actors, size_t hero,
                   float radius);

    bool ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const override;
    bool blocked(const Vec3& from, const Vec3& to) const override;
    bool water(const Vec3& at, float& surface) const override;
    bool ray(const Vec3& from, const Vec3& to, bool water_hits, HeroRay& hit) const override;
    bool ray_parts(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                   HeroRay& hit) const override;
    void bodies(const Vec3& near, float reach, std::vector<CharBody>& out) const override;

private:
    std::shared_ptr<const HeroWorld> surface_;
    std::shared_ptr<const ActorScene> actors_;
    size_t hero_;
};

}
