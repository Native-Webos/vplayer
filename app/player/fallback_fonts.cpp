// SPDX-License-Identifier: GPL-3.0-or-later
#include "fallback_fonts.hpp"

#include <fstream>
#include <iterator>

namespace vplayer {

std::vector<wnk::media::FontAttachment> fallback_fonts(const std::string &font_dir) {
    std::vector<wnk::media::FontAttachment> out;
    for (const char *script : {"Latin", "Arabic", "Hebrew", "Thai", "Devanagari", "Bengali", "Gurmukhi", "Gujarati", "Oriya",
                               "Tamil", "Telugu", "Kannada", "Malayalam", "Armenian"}) {
        const std::string name = std::string("Fallback-") + script + ".ttf";
        std::ifstream in(font_dir + "/" + name, std::ios::binary);
        std::vector<uint8_t> data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (!data.empty()) out.push_back({name, std::make_shared<const std::vector<uint8_t>>(std::move(data))});
    }
    return out;
}

}  // namespace vplayer
