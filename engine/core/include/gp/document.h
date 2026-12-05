#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace gp {

class DaedalusVm;

struct DocumentLine {
    std::string text;
    bool wrap = false;
    std::array<int32_t, 4> margins{};
    bool pixels = true;
};

struct DocumentPage {
    std::string texture;
    bool scaled = false;
    std::string font;
    std::array<int32_t, 4> margins{};
    bool pixels = true;
    std::vector<DocumentLine> lines;
};

struct Document {
    int32_t id = -1;
    bool map = false;
    std::string level;
    std::array<int32_t, 4> level_coords{};
    std::vector<DocumentPage> pages;
};

class Documents {
public:
    explicit Documents(DaedalusVm& vm);

    void install();
    const Document* shown() const;
    const Document* find(int32_t id) const;
    void close();

private:
    Document* get(int32_t id);
    std::vector<DocumentPage*> pages_of(Document& document, int32_t page);
    int32_t create(bool map);

    DaedalusVm& vm_;
    std::vector<Document> documents_;
    std::string default_font_;
    int32_t next_ = 1;
    int32_t shown_ = -1;
};

}
