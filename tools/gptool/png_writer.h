#pragma once

#include <cstdint>
#include <string>

bool write_png_rgba(const std::string& path, uint32_t width, uint32_t height, const uint8_t* rgba,
                    std::string* error = nullptr);
