#include "gp/document.h"

#include "gp/daedalus.h"
#include "gp/vfs.h"

#include <algorithm>

namespace gp {

namespace {

constexpr size_t kKeptDocuments = 16;

}

Documents::Documents(DaedalusVm& vm) : vm_(vm) {}

int32_t Documents::create(bool map) {
    if (documents_.size() >= kKeptDocuments) {
        documents_.erase(std::remove_if(documents_.begin(), documents_.end(),
                                        [this](const Document& document) { return document.id != shown_; }),
                         documents_.end());
    }
    Document document;
    document.id = next_++;
    document.map = map;
    documents_.push_back(std::move(document));
    return documents_.back().id;
}

Document* Documents::get(int32_t id) {
    for (Document& document : documents_) {
        if (document.id == id) return &document;
    }
    return nullptr;
}

const Document* Documents::find(int32_t id) const {
    for (const Document& document : documents_) {
        if (document.id == id) return &document;
    }
    return nullptr;
}

const Document* Documents::shown() const {
    return shown_ >= 0 ? find(shown_) : nullptr;
}

void Documents::close() {
    shown_ = -1;
}

std::vector<DocumentPage*> Documents::pages_of(Document& document, int32_t page) {
    std::vector<DocumentPage*> pages;
    if (page < 0) {
        for (DocumentPage& each : document.pages) pages.push_back(&each);
        return pages;
    }
    if (static_cast<size_t>(page) >= document.pages.size()) {
        document.pages.resize(static_cast<size_t>(page) + 1);
        document.pages.back().font = default_font_;
    }
    pages.push_back(&document.pages[static_cast<size_t>(page)]);
    return pages;
}

void Documents::install() {
    vm_.register_external("DOC_CREATE", [this](DaedalusVm& v) { v.push_int(create(false)); });
    vm_.register_external("DOC_CREATEMAP", [this](DaedalusVm& v) { v.push_int(create(true)); });
    vm_.register_external("DOC_SETPAGES", [this](DaedalusVm& v) {
        const int32_t count = v.pop_int();
        Document* document = get(v.pop_int());
        if (!document || count < 0) return;
        document->pages.resize(static_cast<size_t>(count));
    });
    vm_.register_external("DOC_SETPAGE", [this](DaedalusVm& v) {
        const int32_t scale = v.pop_int();
        const std::string texture = v.pop_string();
        const int32_t page = v.pop_int();
        Document* document = get(v.pop_int());
        if (!document) return;
        for (DocumentPage* each : pages_of(*document, page)) {
            each->texture = to_upper_ascii(texture);
            each->scaled = scale != 0;
        }
    });
    vm_.register_external("DOC_SETFONT", [this](DaedalusVm& v) {
        const std::string font = v.pop_string();
        const int32_t page = v.pop_int();
        Document* document = get(v.pop_int());
        if (!document) return;
        const std::string name = to_upper_ascii(font);
        if (page < 0) default_font_ = name;
        for (DocumentPage* each : pages_of(*document, page)) each->font = name;
    });
    vm_.register_external("DOC_SETMARGINS", [this](DaedalusVm& v) {
        const int32_t pixels = v.pop_int();
        const int32_t bottom = v.pop_int();
        const int32_t right = v.pop_int();
        const int32_t top = v.pop_int();
        const int32_t left = v.pop_int();
        const int32_t page = v.pop_int();
        Document* document = get(v.pop_int());
        if (!document) return;
        for (DocumentPage* each : pages_of(*document, page)) {
            each->margins = {left, top, right, bottom};
            each->pixels = pixels != 0;
        }
    });
    auto print = [this](bool wrap) {
        return [this, wrap](DaedalusVm& v) {
            const std::string text = v.pop_string();
            const int32_t page = v.pop_int();
            Document* document = get(v.pop_int());
            if (!document) return;
            for (DocumentPage* each : pages_of(*document, page)) {
                each->lines.push_back({text, wrap, each->margins, each->pixels});
            }
        };
    };
    vm_.register_external("DOC_PRINTLINE", print(false));
    vm_.register_external("DOC_PRINTLINES", print(true));
    vm_.register_external("DOC_SHOW", [this](DaedalusVm& v) {
        const int32_t id = v.pop_int();
        if (get(id)) shown_ = id;
    });
    vm_.register_external("DOC_SETLEVEL", [this](DaedalusVm& v) {
        const std::string level = v.pop_string();
        Document* document = get(v.pop_int());
        if (document) document->level = to_upper_ascii(level);
    });
    vm_.register_external("DOC_SETLEVELCOORDS", [this](DaedalusVm& v) {
        const int32_t bottom = v.pop_int();
        const int32_t right = v.pop_int();
        const int32_t top = v.pop_int();
        const int32_t left = v.pop_int();
        Document* document = get(v.pop_int());
        if (document) document->level_coords = {left, top, right, bottom};
    });
}

}
