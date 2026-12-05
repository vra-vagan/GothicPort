#pragma once

#import <Foundation/Foundation.h>

#include "gp/vfs.h"

#include <memory>
#include <string>
#include <vector>

std::shared_ptr<gp::Vfs> shared_vfs(NSString* directory, std::vector<std::string>* errors = nullptr);
