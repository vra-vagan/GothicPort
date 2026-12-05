#pragma once

#include "gp/actor.h"
#include "gp/geometry.h"
#include "gp/zones.h"

namespace gp {

struct CharBody {
    Vec3 center;
    float radius_x = 15;
    float radius_z = 15;
    float half_height = 90;
    float yaw = 0;
};

CharBody char_body(const ActorAsset& asset, const Actor& actor);
CharBody char_body_moved(const CharBody& body, const Vec3& from, const Vec3& to);
bool char_contact(const CharBody& a, const CharBody& b, Vec3& normal, float& gap);
Vec3 char_slide(const Vec3& normal, float gap, const Vec3& move);

}
