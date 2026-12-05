#include "test.h"

#include "gp/vfs.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace {

namespace fs = std::filesystem;

struct Item {
    std::string name;
    bool directory = false;
    uint32_t first_child = 0;
    std::string data;
    bool last = false;
};

void put32(std::string& out, size_t pos, uint32_t v) { std::memcpy(&out[pos], &v, 4); }

std::string build_vdf(const std::vector<Item>& items, uint32_t timestamp, bool gothic2 = true) {
    constexpr size_t kHeader = 296;
    constexpr size_t kEntry = 80;
    std::string out(kHeader + items.size() * kEntry, '\0');
    std::memcpy(&out[256], gothic2 ? "PSVDSC_V2.00\n\r\n\r" : "PSVDSC_V2.00\r\n\r\n", 16);

    uint32_t file_count = 0;
    uint32_t data_size = 0;
    for (const Item& item : items) {
        if (!item.directory) {
            ++file_count;
            data_size += static_cast<uint32_t>(item.data.size());
        }
    }
    put32(out, 272, static_cast<uint32_t>(items.size()));
    put32(out, 276, file_count);
    put32(out, 280, timestamp);
    put32(out, 284, data_size);
    put32(out, 288, kHeader);
    put32(out, 292, kEntry);

    std::string data;
    for (size_t i = 0; i < items.size(); ++i) {
        const Item& item = items[i];
        const size_t pos = kHeader + i * kEntry;
        std::string name = item.name;
        name.resize(64, ' ');
        std::memcpy(&out[pos], name.data(), 64);
        const uint32_t offset = item.directory ? item.first_child : static_cast<uint32_t>(out.size() + data.size());
        put32(out, pos + 64, offset);
        put32(out, pos + 68, item.directory ? 0 : static_cast<uint32_t>(item.data.size()));
        put32(out, pos + 72, (item.directory ? 0x80000000u : 0) | (item.last ? 0x40000000u : 0));
        if (!item.directory) data += item.data;
    }
    return out + data;
}

std::string write_temp(const std::string& file_name, const std::string& bytes) {
    const fs::path dir = fs::temp_directory_path() / "gptests";
    fs::create_directories(dir);
    const fs::path path = dir / file_name;
    std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return path.string();
}

std::string as_string(std::span<const std::byte> bytes) {
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

}

GP_TEST(vdf_parses_directory_tree) {
    const auto path = write_temp("tree.vdf", build_vdf({
        {.name = "TEXTURES", .directory = true, .first_child = 2},
        {.name = "README.TXT", .data = "root file", .last = true},
        {.name = "WOOD-C.TEX", .data = "wood", .last = true},
    }, 0x2D6B0000));

    std::string error;
    auto archive = gp::VdfArchive::open(path, &error);
    GP_REQUIRE(archive != nullptr);
    GP_CHECK(archive->flavor() == gp::VdfFlavor::Gothic2);
    GP_CHECK(archive->declared_file_count() == 2);
    GP_REQUIRE(archive->entries().size() == 2);
    GP_CHECK(archive->entries()[0].path == "TEXTURES/WOOD-C.TEX");
    GP_CHECK(archive->entries()[0].name == "WOOD-C.TEX");
    GP_CHECK(as_string(archive->data(archive->entries()[0])) == "wood");
    GP_CHECK(archive->entries()[1].path == "README.TXT");
    GP_CHECK(as_string(archive->data(archive->entries()[1])) == "root file");
}

GP_TEST(vdf_detects_gothic1_signature) {
    const auto path = write_temp("g1.vdf", build_vdf({{.name = "A.TXT", .data = "a", .last = true}}, 1, false));
    auto archive = gp::VdfArchive::open(path);
    GP_REQUIRE(archive != nullptr);
    GP_CHECK(archive->flavor() == gp::VdfFlavor::Gothic1);
}

GP_TEST(vdf_rejects_garbage) {
    const auto path = write_temp("garbage.vdf", std::string(400, 'x'));
    std::string error;
    GP_CHECK(gp::VdfArchive::open(path, &error) == nullptr);
    GP_CHECK(error.find("signature") != std::string::npos);
}

GP_TEST(vdf_rejects_out_of_bounds_file) {
    std::string bytes = build_vdf({{.name = "A.TXT", .data = "abc", .last = true}}, 1);
    bytes.resize(bytes.size() - 2);
    const auto path = write_temp("truncated.vdf", bytes);
    GP_CHECK(gp::VdfArchive::open(path) == nullptr);
}

GP_TEST(vfs_newer_archive_overrides_older) {
    const auto old_path = write_temp("old.vdf", build_vdf({{.name = "A.TXT", .data = "old", .last = true}}, 100));
    const auto new_path = write_temp("new.vdf", build_vdf({{.name = "A.TXT", .data = "new", .last = true}}, 200));
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_archive(new_path));
    GP_REQUIRE(vfs.mount_archive(old_path));
    GP_CHECK(as_string(vfs.read("A.TXT")) == "new");
    GP_CHECK(vfs.file_count() == 1);
}

GP_TEST(vfs_lookup_is_case_insensitive) {
    const auto path = write_temp("case.vdf", build_vdf({{.name = "NEWWORLD.ZEN", .data = "zen", .last = true}}, 1));
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_archive(path));
    GP_CHECK(as_string(vfs.read("newworld.zen")) == "zen");
    GP_CHECK(vfs.find("NewWorld.Zen") != nullptr);
    GP_CHECK(vfs.read("missing.zen").empty());
}

GP_TEST(integration_gothic2_data) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    std::vector<std::string> errors;
    GP_REQUIRE(vfs.mount_game(dir, &errors) >= 20);
    GP_CHECK(errors.empty());
    GP_CHECK(vfs.file_count() > 30000);
    GP_CHECK(vfs.find("NEWWORLD.ZEN") != nullptr);
    GP_CHECK(vfs.find("ADDONWORLD.ZEN") != nullptr);
    for (const auto& archive : vfs.archives()) {
        GP_CHECK(archive->flavor() == gp::VdfFlavor::Gothic2);
        GP_CHECK(archive->entries().size() == archive->declared_file_count());
    }
}

GP_TEST(integration_gothic1_data) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    std::vector<std::string> errors;
    GP_REQUIRE(vfs.mount_game(dir, &errors) >= 10);
    GP_CHECK(errors.empty());
    GP_CHECK(vfs.find("WORLD.ZEN") != nullptr);
}
