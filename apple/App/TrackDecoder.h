#pragma once

#include "gp/track_music.h"
#include "gp/vfs.h"

#include <memory>

gp::TrackOpener gp_track_opener(std::shared_ptr<const gp::Vfs> vfs);
