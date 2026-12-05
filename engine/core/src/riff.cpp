#include "gp/riff.h"

namespace gp {

std::string riff_text(std::span<const std::byte> data) {
    std::string text;
    text.reserve(data.size() / 2);
    for (size_t i = 0; i + 1 < data.size(); i += 2) {
        const uint16_t unit = riff_u16(data, i);
        if (unit == 0) break;
        text.push_back(unit < 0x100 ? char(unit) : '?');
    }
    return text;
}

}
