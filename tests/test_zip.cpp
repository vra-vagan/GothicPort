#include "test.h"

#include "gp/zip.h"

#include <zlib.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

struct Item {
    std::string name;
    std::string text;
    bool deflate = false;
    bool zip64 = false;
};

void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(uint8_t(value));
    out.push_back(uint8_t(value >> 8));
}

void put32(std::vector<uint8_t>& out, uint32_t value) {
    put16(out, uint16_t(value));
    put16(out, uint16_t(value >> 16));
}

void put64(std::vector<uint8_t>& out, uint64_t value) {
    put32(out, uint32_t(value));
    put32(out, uint32_t(value >> 32));
}

std::vector<uint8_t> deflate_raw(const std::string& text) {
    z_stream stream{};
    deflateInit2(&stream, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    std::vector<uint8_t> out(deflateBound(&stream, uLong(text.size())));
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(text.data()));
    stream.avail_in = uInt(text.size());
    stream.next_out = out.data();
    stream.avail_out = uInt(out.size());
    deflate(&stream, Z_FINISH);
    out.resize(stream.total_out);
    deflateEnd(&stream);
    return out;
}

std::vector<uint8_t> build_zip(const std::vector<Item>& items, bool zip64_end) {
    std::vector<uint8_t> zip;
    std::vector<uint8_t> central;
    for (const Item& item : items) {
        const std::vector<uint8_t> data = item.deflate ? deflate_raw(item.text)
                                                       : std::vector<uint8_t>(item.text.begin(), item.text.end());
        const uint32_t crc = uint32_t(crc32(0, reinterpret_cast<const Bytef*>(item.text.data()), uInt(item.text.size())));
        const uint16_t method = item.deflate ? 8 : 0;
        const uint64_t offset = zip.size();
        put32(zip, 0x04034b50);
        put16(zip, 45);
        put16(zip, 0x800);
        put16(zip, method);
        put32(zip, 0);
        put32(zip, crc);
        put32(zip, item.zip64 ? 0xffffffffu : uint32_t(data.size()));
        put32(zip, item.zip64 ? 0xffffffffu : uint32_t(item.text.size()));
        put16(zip, uint16_t(item.name.size()));
        put16(zip, item.zip64 ? 20 : 0);
        zip.insert(zip.end(), item.name.begin(), item.name.end());
        if (item.zip64) {
            put16(zip, 1);
            put16(zip, 16);
            put64(zip, item.text.size());
            put64(zip, data.size());
        }
        zip.insert(zip.end(), data.begin(), data.end());

        put32(central, 0x02014b50);
        put16(central, 45);
        put16(central, 45);
        put16(central, 0x800);
        put16(central, method);
        put32(central, 0);
        put32(central, crc);
        put32(central, item.zip64 ? 0xffffffffu : uint32_t(data.size()));
        put32(central, item.zip64 ? 0xffffffffu : uint32_t(item.text.size()));
        put16(central, uint16_t(item.name.size()));
        put16(central, item.zip64 ? 28 : 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put32(central, 0);
        put32(central, item.zip64 ? 0xffffffffu : uint32_t(offset));
        central.insert(central.end(), item.name.begin(), item.name.end());
        if (item.zip64) {
            put16(central, 1);
            put16(central, 24);
            put64(central, item.text.size());
            put64(central, data.size());
            put64(central, offset);
        }
    }
    const uint64_t directory_offset = zip.size();
    zip.insert(zip.end(), central.begin(), central.end());
    if (zip64_end) {
        const uint64_t record_offset = zip.size();
        put32(zip, 0x06064b50);
        put64(zip, 44);
        put16(zip, 45);
        put16(zip, 45);
        put32(zip, 0);
        put32(zip, 0);
        put64(zip, items.size());
        put64(zip, items.size());
        put64(zip, central.size());
        put64(zip, directory_offset);
        put32(zip, 0x07064b50);
        put32(zip, 0);
        put64(zip, record_offset);
        put32(zip, 1);
    }
    put32(zip, 0x06054b50);
    put16(zip, 0);
    put16(zip, 0);
    put16(zip, zip64_end ? 0xffff : uint16_t(items.size()));
    put16(zip, zip64_end ? 0xffff : uint16_t(items.size()));
    put32(zip, zip64_end ? 0xffffffffu : uint32_t(central.size()));
    put32(zip, zip64_end ? 0xffffffffu : uint32_t(directory_offset));
    put16(zip, 0);
    return zip;
}

std::filesystem::path scratch() {
    const auto dir = std::filesystem::temp_directory_path() / "gptest_zip";
    std::filesystem::create_directories(dir);
    return dir;
}

std::string write(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    return path.string();
}

std::string read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string long_text() {
    std::string text;
    for (int i = 0; i < 20000; ++i) text += "[GAME]\r\nsightValue=" + std::to_string(i % 13) + "\r\n";
    return text;
}

}

GP_TEST(zip_reads_stored_and_deflated_entries) {
    const std::vector<Item> items = {
        {"Gothic II/", "", false, false},
        {"Gothic II/Data/Worlds.vdf", "PSVDF_V2.00", false, false},
        {"Gothic II\\System\\Gothic.ini", long_text(), true, false},
    };
    const std::string path = write(scratch() / "plain.zip", build_zip(items, false));
    std::vector<gp::ZipEntry> entries;
    std::string error;
    GP_REQUIRE(gp::read_zip_directory(path, entries, &error));
    GP_REQUIRE(entries.size() == 3);
    GP_CHECK(entries[0].directory);
    GP_CHECK(entries[2].name == "Gothic II/System/Gothic.ini");
    GP_CHECK(entries[2].method == 8 && entries[2].size == long_text().size() && entries[2].compressed_size < entries[2].size);
    for (size_t i = 1; i < entries.size(); ++i) {
        const auto target = scratch() / ("out" + std::to_string(i));
        uint64_t consumed = 0;
        GP_REQUIRE(gp::extract_zip_entry(path, entries[i], target.string(), [&](uint64_t bytes) {
            consumed += bytes;
            return true;
        }, &error));
        GP_CHECK(read(target) == items[i].text);
        GP_CHECK(consumed == entries[i].compressed_size);
    }
}

GP_TEST(zip_reads_zip64_records) {
    const std::vector<Item> items = {
        {"Data/Speech1.vdf", long_text(), true, true},
        {"System/GothicGame.ini", "[INFO]", false, true},
    };
    const std::string path = write(scratch() / "large.zip", build_zip(items, true));
    std::vector<gp::ZipEntry> entries;
    std::string error;
    GP_REQUIRE(gp::read_zip_directory(path, entries, &error));
    GP_REQUIRE(entries.size() == 2);
    GP_CHECK(entries[0].size == long_text().size());
    GP_CHECK(entries[1].header_offset > 0 && entries[1].size == 6);
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto target = scratch() / ("large" + std::to_string(i));
        GP_REQUIRE(gp::extract_zip_entry(path, entries[i], target.string(), {}, &error));
        GP_CHECK(read(target) == items[i].text);
    }
}

GP_TEST(zip_rejects_corrupt_and_cancelled_entries) {
    std::vector<uint8_t> bytes = build_zip({{"Data/a.vdf", "abcdef", false, false}}, false);
    const std::string good = write(scratch() / "good.zip", bytes);
    std::vector<gp::ZipEntry> entries;
    std::string error;
    GP_REQUIRE(gp::read_zip_directory(good, entries, &error));
    GP_CHECK(!gp::extract_zip_entry(good, entries[0], (scratch() / "cancel").string(), [](uint64_t) { return false; },
                                    &error));
    GP_CHECK(error == "cancelled");
    bytes[30 + 10] ^= 0x20;
    const std::string bad = write(scratch() / "bad.zip", bytes);
    GP_REQUIRE(gp::read_zip_directory(bad, entries, &error));
    GP_CHECK(!gp::extract_zip_entry(bad, entries[0], (scratch() / "bad").string(), {}, &error));
    GP_CHECK(error.find("checksum") != std::string::npos);
    GP_CHECK(!gp::read_zip_directory((scratch() / "out1").string(), entries, &error));
}
