#include "world_preview.h"

#include "wp_texture_table.h"
#include "miniz.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <array>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

static const int TILE_W = 16;
static const int TILE_H = 8;
static const int SIDE_V = 8;
static const int MARGIN = 10;
static const int MAX_REGIONS = 128;
static const int COLUMN_CAP = 64;
static const int ATLAS_COLUMNS = 48;
static const uint8_t MAP_BG[4] = {18, 22, 30, 255};

struct SectionBlocks {
    int32_t y = 0;
    std::vector<std::string> palette;
    std::vector<std::string> props;
    uint32_t bits = 0;
    uint32_t per_long = 0;
    uint64_t mask = 0;
    std::vector<int64_t> data;
    bool air_only = false;

    bool block_full(int x, int by, int z, size_t* out) const {
        if (data.empty()) {
            if (palette.empty()) return false;
            *out = 0;
            return true;
        }
        size_t index = (size_t)by * 256 + (size_t)z * 16 + (size_t)x;
        size_t per = per_long > 0 ? (size_t)per_long : 1;
        size_t slot = index / per;
        if (slot >= data.size()) return false;
        uint32_t shift = (uint32_t)(index % per) * bits;
        size_t palette_index = (size_t)(((uint64_t)data[slot] >> shift) & mask);
        if (palette_index >= palette.size()) return false;
        *out = palette_index;
        return true;
    }
};

static void trim_mc(const std::string& name, std::string& out) {
    out = name;
    if (out.rfind("minecraft:", 0) == 0) out.erase(0, 10);
}

static uint32_t ceil_log2(size_t value) {
    uint32_t bits = 4;
    while ((1ULL << bits) < value) bits += 1;
    return bits;
}

struct NbtCursor {
    const uint8_t* p;
    size_t n;
    size_t pos = 0;
    bool ok = true;

    const uint8_t* take(size_t k) {
        if (!ok || k > n - pos) {
            ok = false;
            return nullptr;
        }
        const uint8_t* r = p + pos;
        pos += k;
        return r;
    }
    uint8_t rd_u8() {
        const uint8_t* s = take(1);
        return s ? s[0] : 0;
    }
    int64_t rd_be(int width) {
        const uint8_t* s = take(width);
        if (!s) return 0;
        uint64_t v = 0;
        for (int i = 0; i < width; i++) v = (v << 8) | s[i];
        int shift = 64 - width * 8;
        return (int64_t)(v << shift) >> shift;
    }
    bool rd_str(std::string& out) {
        int64_t len = rd_be(2);
        if (!ok || len < 0) return false;
        const uint8_t* s = take((size_t)len);
        if (!s) return false;
        out.assign((const char*)s, (size_t)len);
        return true;
    }
};

struct NbtEntry {
    std::string name;
    uint8_t tag;
    size_t value_pos;
};

static void skip_payload(NbtCursor& c, uint8_t tag) {
    switch (tag) {
        case 1: c.take(1); break;
        case 2: c.take(2); break;
        case 3: c.take(4); break;
        case 4: c.take(8); break;
        case 5: c.take(4); break;
        case 6: c.take(8); break;
        case 7: {
            int64_t len = c.rd_be(4);
            if (len > 0) c.take((size_t)len);
            break;
        }
        case 8: {
            std::string s;
            c.rd_str(s);
            break;
        }
        case 9: {
            uint8_t item_tag = c.rd_u8();
            int64_t len = c.rd_be(4);
            if (item_tag == 0 || len <= 0) break;
            for (int64_t i = 0; i < len && c.ok; i++) skip_payload(c, item_tag);
            break;
        }
        case 10: {
            for (;;) {
                uint8_t t = c.rd_u8();
                if (!c.ok || t == 0) break;
                std::string name;
                if (!c.rd_str(name)) break;
                skip_payload(c, t);
            }
            break;
        }
        case 11: {
            int64_t len = c.rd_be(4);
            if (len > 0) c.take((size_t)len * 4);
            break;
        }
        case 12: {
            int64_t len = c.rd_be(4);
            if (len > 0) c.take((size_t)len * 8);
            break;
        }
        default: c.ok = false; break;
    }
}

static bool read_compound_entries(NbtCursor& c, std::vector<NbtEntry>& out) {
    for (;;) {
        uint8_t tag = c.rd_u8();
        if (!c.ok) return false;
        if (tag == 0) return true;
        NbtEntry e;
        e.tag = tag;
        if (!c.rd_str(e.name)) return false;
        e.value_pos = c.pos;
        out.push_back(std::move(e));
        skip_payload(c, tag);
        if (!c.ok) return false;
    }
}

static const NbtEntry* find_entry(const std::vector<NbtEntry>& entries, const char* name) {
    for (const NbtEntry& e : entries)
        if (e.name == name) return &e;
    return nullptr;
}

static bool inflate_body(const uint8_t* body, size_t len, int compression, std::vector<uint8_t>& out) {
    out.clear();
    if (compression == 2) {
        size_t out_len = 0;
        void* p = tinfl_decompress_mem_to_heap(body, len, &out_len, TINFL_FLAG_PARSE_ZLIB_HEADER);
        if (!p || out_len == 0) return false;
        out.assign((uint8_t*)p, (uint8_t*)p + out_len);
        mz_free(p);
        return true;
    }
    if (compression == 1) {
        if (len < 18) return false;
        size_t pos = 10;
        uint8_t flg = body[3];
        if (flg & 4) {
            uint16_t xlen = (uint16_t)(body[pos] | (body[pos + 1] << 8));
            pos += 2 + xlen;
        }
        if (flg & 8) {
            while (pos < len && body[pos] != 0) pos++;
            pos++;
        }
        if (flg & 16) {
            while (pos < len && body[pos] != 0) pos++;
            pos++;
        }
        if (flg & 2) pos += 2;
        if (pos >= len) return false;
        size_t out_len = 0;
        void* p = tinfl_decompress_mem_to_heap(body + pos, len - pos, &out_len, 0);
        if (!p || out_len == 0) return false;
        if (len - pos < 8) {
            mz_free(p);
            return false;
        }
        uint32_t want_crc = 0, want_size = 0;
        std::memcpy(&want_crc, body + len - 8, 4);
        std::memcpy(&want_size, body + len - 4, 4);
        uint32_t crc = 0xFFFFFFFFu;
        const uint8_t* plain = (const uint8_t*)p;
        for (size_t i = 0; i < out_len; i++) {
            crc ^= plain[i];
            for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
        uint32_t final_crc = crc ^ 0xFFFFFFFFu;
        bool valid = final_crc == want_crc && (uint32_t)(out_len & 0xFFFFFFFFu) == want_size;
        if (!valid) {
            mz_free(p);
            return false;
        }
        out.assign((uint8_t*)p, (uint8_t*)p + out_len);
        mz_free(p);
        return true;
    }
    return false;
}

static void properties_code(const uint8_t* base, size_t base_len, const NbtEntry& props_entry, std::string& out) {
    out.clear();
    if (props_entry.tag != 10) return;
    NbtCursor c{base, base_len, props_entry.value_pos, true};
    std::vector<NbtEntry> entries;
    if (!read_compound_entries(c, entries)) return;
    std::vector<std::string> parts;
    for (const NbtEntry& e : entries) {
        if (e.tag != 8) continue;
        std::string value;
        NbtCursor v{base, base_len, e.value_pos, true};
        if (!v.rd_str(value)) continue;
        parts.push_back(e.name + "=" + value);
    }
    std::sort(parts.begin(), parts.end());
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out.push_back(';');
        out += parts[i];
    }
}

static bool parse_section(const uint8_t* base, size_t base_len, const NbtEntry& section, SectionBlocks& out) {
    std::vector<NbtEntry> section_entries;
    {
        NbtCursor c{base, base_len, section.value_pos, true};
        if (section.tag != 10 || !read_compound_entries(c, section_entries)) return false;
    }
    const NbtEntry* y_entry = find_entry(section_entries, "Y");
    if (y_entry && y_entry->tag >= 1 && y_entry->tag <= 4) {
        static const int width_by_tag[5] = {0, 1, 2, 4, 8};
        NbtCursor v{base, base_len, y_entry->value_pos, true};
        out.y = (int32_t)v.rd_be(width_by_tag[y_entry->tag]);
        if (!v.ok) return false;
    }
    const NbtEntry* states_entry = find_entry(section_entries, "block_states");
    std::vector<NbtEntry> state_entries;
    if (states_entry && states_entry->tag == 10) {
        NbtCursor c{base, base_len, states_entry->value_pos, true};
        if (!read_compound_entries(c, state_entries)) return false;
    }
    const NbtEntry* palette_entry = find_entry(state_entries, "palette");
    if (!palette_entry || palette_entry->tag != 9) return false;
    {
        NbtCursor c{base, base_len, palette_entry->value_pos, true};
        uint8_t item_tag = c.rd_u8();
        int64_t len = c.rd_be(4);
        if (!c.ok) return false;
        if (item_tag == 0 || len <= 0) return false;
        for (int64_t i = 0; i < len && c.ok; i++) {
            size_t item_pos = c.pos;
            std::vector<NbtEntry> item_entries;
            bool parsed = item_tag == 10 && read_compound_entries(c, item_entries);
            const NbtEntry* name_entry = parsed ? find_entry(item_entries, "Name") : nullptr;
            if (name_entry && name_entry->tag == 8) {
                std::string name;
                NbtCursor v{base, base_len, name_entry->value_pos, true};
                if (v.rd_str(name)) {
                    out.palette.push_back(std::move(name));
                    const NbtEntry* props_entry = find_entry(item_entries, "Properties");
                    std::string code;
                    if (props_entry) properties_code(base, base_len, *props_entry, code);
                    out.props.push_back(std::move(code));
                }
            }
            if (item_tag != 10) skip_payload(c, item_tag);
        }
        if (!c.ok) return false;
    }
    if (out.palette.empty()) return false;
    out.air_only = true;
    for (const std::string& name : out.palette) {
        std::string base_name;
        trim_mc(name, base_name);
        if (base_name != "air" && base_name != "cave_air" && base_name != "void_air") {
            out.air_only = false;
            break;
        }
    }
    const NbtEntry* data_entry = find_entry(state_entries, "data");
    if (data_entry && (data_entry->tag == 12 || data_entry->tag == 9)) {
        NbtCursor c{base, base_len, data_entry->value_pos, true};
        if (data_entry->tag == 12) {
            int64_t len = c.rd_be(4);
            for (int64_t i = 0; i < len && c.ok; i++) out.data.push_back(c.rd_be(8));
        } else {
            uint8_t item_tag = c.rd_u8();
            int64_t len = c.rd_be(4);
            for (int64_t i = 0; i < len && c.ok; i++) {
                static const uint32_t tag_width[5] = {0, 1, 2, 4, 8};
                if (item_tag >= 1 && item_tag <= 4) {
                    out.data.push_back(c.rd_be(tag_width[item_tag]));
                } else {
                    skip_payload(c, item_tag);
                }
            }
        }
        if (!c.ok) return false;
    }
    out.bits = out.palette.size() <= 1 ? 4 : ceil_log2(out.palette.size());
    out.per_long = 64 / out.bits;
    out.mask = (1ULL << out.bits) - 1;
    return true;
}

static bool load_chunk_sections(const uint8_t* file, size_t file_len, int lcx, int lcz,
                                std::vector<SectionBlocks>& out) {
    out.clear();
    if (file_len < 8192) return false;
    size_t index = (size_t)lcz * 32 + (size_t)lcx;
    const uint8_t* head = file + index * 4;
    size_t offset = ((size_t)head[0] << 16) | ((size_t)head[1] << 8) | head[2];
    if (offset == 0) return false;
    size_t start = offset * 4096;
    if (start + 5 > file_len) return false;
    size_t length = ((size_t)file[start] << 24) | ((size_t)file[start + 1] << 16) |
                    ((size_t)file[start + 2] << 8) | file[start + 3];
    uint8_t compression = file[start + 4];
    if (length == 0 || start + 4 + length > file_len) return false;
    const uint8_t* body = file + start + 5;
    std::vector<uint8_t> inflated;
    const uint8_t* root_data = nullptr;
    size_t root_len = 0;
    if (compression == 3) {
        root_data = body;
        root_len = length - 1;
    } else if (compression == 1 || compression == 2) {
        if (!inflate_body(body, length - 1, compression, inflated)) return false;
        root_data = inflated.data();
        root_len = inflated.size();
    } else {
        return false;
    }
    NbtCursor c{root_data, root_len, 0, true};
    uint8_t root_tag = c.rd_u8();
    if (!c.ok || root_tag != 10) return false;
    std::string root_name;
    if (!c.rd_str(root_name)) return false;
    std::vector<NbtEntry> root_entries;
    if (!read_compound_entries(c, root_entries)) return false;
    const NbtEntry* sections_entry = find_entry(root_entries, "sections");
    if (!sections_entry) {
        const NbtEntry* level_entry = find_entry(root_entries, "Level");
        if (level_entry && level_entry->tag == 10) {
            NbtCursor lc{root_data, root_len, level_entry->value_pos, true};
            std::vector<NbtEntry> level_entries;
            if (!read_compound_entries(lc, level_entries)) return false;
            sections_entry = find_entry(level_entries, "Sections");
        }
    }
    if (!sections_entry || sections_entry->tag != 9) return false;
    NbtCursor sc{root_data, root_len, sections_entry->value_pos, true};
    uint8_t item_tag = sc.rd_u8();
    int64_t len = sc.rd_be(4);
    if (!sc.ok) return false;
    for (int64_t i = 0; i < len && sc.ok; i++) {
        if (item_tag != 10) {
            skip_payload(sc, item_tag);
            continue;
        }
        NbtEntry section{std::string(), 10, sc.pos};
        std::vector<NbtEntry> section_entries;
        if (!read_compound_entries(sc, section_entries)) break;
        SectionBlocks blocks;
        if (parse_section(root_data, root_len, section, blocks)) out.push_back(std::move(blocks));
    }
    if (!sc.ok) return false;
    std::stable_sort(out.begin(), out.end(),
                     [](const SectionBlocks& a, const SectionBlocks& b) { return a.y > b.y; });
    return true;
}

struct NameTables {
    std::vector<std::string> names;
    std::vector<std::string> props;
    std::unordered_map<std::string, uint16_t> name_ids;
    std::unordered_map<std::string, uint16_t> props_ids;

    uint16_t name_id(const std::string& name) {
        auto it = name_ids.find(name);
        if (it != name_ids.end()) return it->second;
        uint16_t id = names.size() <= 65535 ? (uint16_t)names.size() : (uint16_t)65535;
        names.push_back(name);
        name_ids.emplace(name, id);
        return id;
    }
    uint16_t props_id(const std::string& value) {
        auto it = props_ids.find(value);
        if (it != props_ids.end()) return it->second;
        uint16_t id = props.size() <= 65535 ? (uint16_t)props.size() : (uint16_t)65535;
        props.push_back(value);
        props_ids.emplace(value, id);
        return id;
    }
};

struct FullColumn {
    int32_t bx = 0;
    int32_t bz = 0;
    std::vector<uint32_t> blocks;
    void push(int32_t y, uint16_t name_id, uint16_t props_id) {
        blocks.push_back((uint32_t)y);
        blocks.push_back((uint32_t)name_id << 16 | props_id);
    }
    int32_t block_y(size_t i) const { return (int32_t)blocks[i * 2]; }
    uint16_t block_name(size_t i) const { return (uint16_t)(blocks[i * 2 + 1] >> 16); }
    uint16_t block_props(size_t i) const { return (uint16_t)(blocks[i * 2 + 1] & 0xFFFF); }
    size_t len() const { return blocks.size() / 2; }
};

struct ChunkKey {
    int32_t rx, rz, lcx, lcz;
    bool operator==(const ChunkKey& o) const {
        return rx == o.rx && rz == o.rz && lcx == o.lcx && lcz == o.lcz;
    }
};
struct ChunkKeyHash {
    size_t operator()(const ChunkKey& k) const {
        uint64_t v = (uint32_t)k.rx;
        v = v * 1000003u + (uint32_t)k.rz;
        v = v * 1000003u + (uint32_t)k.lcx;
        v = v * 1000003u + (uint32_t)k.lcz;
        return (size_t)v;
    }
};
using SectionsMap = std::unordered_map<ChunkKey, std::vector<SectionBlocks>, ChunkKeyHash>;

struct AtlasState {
    std::vector<uint8_t> rgba;
    int32_t width = 0;
};
static AtlasState g_atlas;

static inline uint8_t* atlas_at(size_t x, size_t y) {
    return &g_atlas.rgba[(y * (size_t)g_atlas.width + x) * 4];
}

static void sample_cell(uint16_t cell, size_t tx, size_t ty, uint8_t out[4]) {
    int32_t cell_size = g_atlas.width / ATLAS_COLUMNS;
    size_t cx = (size_t)(cell % ATLAS_COLUMNS) * (size_t)cell_size +
                std::min(tx, (size_t)std::max(cell_size - 1, 0));
    size_t cy = (size_t)(cell / ATLAS_COLUMNS) * (size_t)cell_size +
                std::min(ty, (size_t)std::max(cell_size - 1, 0));
    uint8_t* px = atlas_at(cx, cy);
    out[0] = px[0];
    out[1] = px[1];
    out[2] = px[2];
    out[3] = px[3];
}

static const char* VEGETATION_NAMES[] = {
    "short_grass", "tall_grass", "fern", "large_fern", "large_fern_top", "dead_bush",
    "sugar_cane", "poppy", "dandelion", "blue_orchid", "allium", "azure_bluet",
    "oxeye_daisy", "cornflower", "lily_of_the_valley", "wither_rose", "torchflower",
    "torchflower_crop", "pitcher_plant", "pitcher_crop", "sunflower", "lilac",
    "rose_bush", "peony", "pink_petals", "wildflowers", "glow_lichen", "hanging_roots",
    "spore_blossom", "sea_pickle", "lily_pad", "frogspawn", "bamboo", "bamboo_sapling",
    "nether_wart", "wheat", "carrots", "potatoes", "beetroots", "melon_stem",
    "pumpkin_stem", "attached_melon_stem", "attached_pumpkin_stem", "sweet_berry_bush",
    "cocoa", "crimson_roots", "warped_roots", "nether_sprouts", "red_mushroom",
    "brown_mushroom", "chorus_plant", "chorus_flower", "moss_carpet", "pale_moss_carpet",
    "azalea", "flowering_azalea", "bush", "firefly_bush", "cactus_flower",
    "short_dry_grass", "tall_dry_grass", "leaf_litter", "big_dripleaf", "small_dripleaf",
    "vine", "kelp", "kelp_plant", "seagrass", "tall_seagrass",
};

static bool is_vegetation(const std::string& base) {
    for (const char* name : VEGETATION_NAMES)
        if (base == name) return true;
    static const char* SUFFIXES[] = {"_sapling", "_tulip", "_coral_fan", "_wall_fan",
                                     "_propagule", "_petals"};
    for (const char* suffix : SUFFIXES) {
        size_t n = base.size(), s = std::strlen(suffix);
        if (n >= s && base.compare(n - s, s, suffix) == 0) return true;
    }
    auto ends = [&](const char* suffix) {
        size_t n = base.size(), s = std::strlen(suffix);
        return n >= s && base.compare(n - s, s, suffix) == 0;
    };
    if (ends("vine") || ends("vines") || ends("vines_plant")) return true;
    if (ends("seagrass") || (ends("coral") && !ends("coral_block"))) return true;
    return false;
}

static void tint_for(const std::string& name, bool& has, float tint[3]) {
    has = false;
    std::string base;
    trim_mc(name, base);
    if (base == "grass_block" || base == "grass_block_top" || base == "short_grass" ||
        base == "tall_grass" || base == "fern" || base == "large_fern_top") {
        tint[0] = 145.0f / 255.0f;
        tint[1] = 189.0f / 255.0f;
        tint[2] = 89.0f / 255.0f;
        has = true;
        return;
    }
    auto ends = [&](const char* suffix) {
        size_t n = base.size(), s = std::strlen(suffix);
        return n >= s && base.compare(n - s, s, suffix) == 0;
    };
    if (ends("_leaves") || base == "vine") {
        tint[0] = 119.0f / 255.0f;
        tint[1] = 171.0f / 255.0f;
        tint[2] = 47.0f / 255.0f;
        has = true;
        return;
    }
    if (base.find("water") != std::string::npos) {
        tint[0] = 63.0f / 255.0f;
        tint[1] = 118.0f / 255.0f;
        tint[2] = 228.0f / 255.0f;
        has = true;
        return;
    }
}

static bool props_value(const std::string& props, const char* key, std::string& out) {
    size_t key_len = std::strlen(key);
    size_t pos = 0;
    while (pos <= props.size()) {
        size_t end = props.find(';', pos);
        if (end == std::string::npos) end = props.size();
        size_t eq = props.find('=', pos);
        if (eq != std::string::npos && eq < end) {
            if (eq - pos == key_len && props.compare(pos, key_len, key) == 0) {
                out.assign(props, eq + 1, end - eq - 1);
                return true;
            }
        }
        if (end == props.size()) break;
        pos = end + 1;
    }
    return false;
}

static uint32_t rotation_quarters(const std::string& props) {
    std::string facing;
    if (props_value(props, "facing", facing)) {
        if (facing == "east") return 1;
        if (facing == "south") return 2;
        if (facing == "west") return 3;
        return 0;
    }
    std::string rot;
    if (props_value(props, "rotation", rot)) {
        if (!rot.empty() && rot.find_first_not_of("0123456789") == std::string::npos) {
            unsigned long long value = 0;
            for (char ch : rot) value = value * 10 + (unsigned long long)(ch - '0');
            if (value <= 0xFFFFFFFFull) return (uint32_t)(value / 4);
        }
    }
    return 0;
}

static bool horizontal_axis(const std::string& props) {
    std::string axis;
    if (!props_value(props, "axis", axis)) return false;
    return axis == "x" || axis == "z";
}

static void rot_uv(float u, float v, uint32_t rot, size_t& su, size_t& sv) {
    float nu = u, nv = v;
    switch (rot % 4) {
        case 1: nu = v; nv = 1.0f - u; break;
        case 2: nu = 1.0f - u; nv = 1.0f - v; break;
        case 3: nu = 1.0f - v; nv = u; break;
        default: break;
    }
    float fu = std::clamp(nu * 16.0f, 0.0f, 15.999f);
    float fv = std::clamp(nv * 16.0f, 0.0f, 15.999f);
    su = (size_t)fu;
    sv = (size_t)fv;
}

static void rot16(size_t u, size_t v, uint32_t rot, size_t& su, size_t& sv) {
    size_t m = 15;
    switch (rot % 4) {
        case 1: su = v; sv = m - u; break;
        case 2: su = m - u; sv = m - v; break;
        case 3: su = m - v; sv = u; break;
        default: su = u; sv = v; break;
    }
}

static void recolor_water(uint8_t pixel[4], const float tint[3], float factor) {
    float luminance = ((float)pixel[0] + (float)pixel[1] + (float)pixel[2]) / (3.0f * 255.0f);
    float scale = (0.72f + 0.28f * luminance) * (0.85f + 0.15f * factor);
    for (int i = 0; i < 3; i++) {
        float value = tint[i] * scale * 255.0f;
        value = std::roundf(value);
        value = std::clamp(value, 0.0f, 255.0f);
        pixel[i] = (uint8_t)value;
    }
}

static void tint_pixel(uint8_t pixel[4], const float* tint, float factor) {
    if (tint) {
        for (int i = 0; i < 3; i++)
            pixel[i] = (uint8_t)std::min((float)pixel[i] * tint[i], 255.0f);
    }
    if (std::fabs(factor - 1.0f) > 1.1920929e-7f) {
        for (int i = 0; i < 3; i++)
            pixel[i] = (uint8_t)std::min((float)pixel[i] * factor, 255.0f);
    }
}

static void blend_pixel(std::vector<uint8_t>& buf, int32_t width, int32_t height, int32_t x,
                        int32_t y, const uint8_t color[4], bool solid_on_empty) {
    if (x < 0 || y < 0 || x >= width || y >= height) return;
    size_t index = ((size_t)y * (size_t)width + (size_t)x) * 4;
    if (index + 3 >= buf.size()) return;
    if (solid_on_empty && buf[index + 3] == 0) {
        buf[index] = color[0];
        buf[index + 1] = color[1];
        buf[index + 2] = color[2];
        buf[index + 3] = 255;
        return;
    }
    if (color[3] >= 255) {
        for (int i = 0; i < 4; i++) buf[index + i] = color[i];
        return;
    }
    if (color[3] == 0) return;
    uint32_t alpha = color[3];
    for (int slot = 0; slot < 3; slot++) {
        uint32_t dst = buf[index + slot];
        buf[index + slot] = (uint8_t)((color[slot] * alpha + dst * (255 - alpha)) / 255);
    }
    uint32_t dst_alpha = buf[index + 3];
    buf[index + 3] = (uint8_t)std::min(alpha + dst_alpha * (255 - alpha) / 255, 255u);
}

static bool ends_with(const std::string& value, const char* suffix) {
    size_t n = value.size(), s = std::strlen(suffix);
    return n >= s && value.compare(n - s, s, suffix) == 0;
}

static bool table_lookup(const char* stem, uint16_t& top, uint16_t& side) {
    size_t lo = 0, hi = WP_TEXTURE_TABLE_LEN;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int cmp = std::strcmp(WP_TEXTURE_TABLE[mid].name, stem);
        if (cmp == 0) {
            top = WP_TEXTURE_TABLE[mid].top;
            side = WP_TEXTURE_TABLE[mid].side;
            return true;
        }
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

static void texture_variants(const std::string& stem, std::vector<std::string>& out) {
    auto push = [&](const std::string& value) {
        if (value.empty()) return;
        for (const std::string& existing : out)
            if (existing == value) return;
        out.push_back(value);
    };
    auto strip = [&](const char* suffix, std::string& head) -> bool {
        size_t n = stem.size(), s = std::strlen(suffix);
        if (n >= s && stem.compare(n - s, s, suffix) == 0) {
            head.assign(stem, 0, n - s);
            return true;
        }
        return false;
    };
    std::string head;
    if (strip("_stained_glass_pane", head)) push(head + "_stained_glass");
    if (strip("_glass_pane", head)) push("glass");
    static const char* WOOL_SUFFIXES[] = {"_carpet", "_bed", "_banner", "_wall_banner"};
    for (const char* suffix : WOOL_SUFFIXES)
        if (strip(suffix, head)) push(head + "_wool");
    static const char* SUFFIXES[] = {"_stairs",   "_slab",  "_wall",  "_fence",
                                     "_fence_gate", "_button", "_pressure_plate", "_trapdoor",
                                     "_door",     "_sign",  "_wall_sign",   "_hanging_sign",
                                     "_carpet",   "_bed",   "_banner",      "_pane"};
    for (const char* suffix : SUFFIXES) {
        if (strip(suffix, head)) {
            push(head);
            push(head + "s");
            push(head + "_planks");
            push(head + "_block");
        }
    }
}

static void texture_cells(const std::string& name, uint16_t& top, uint16_t& side) {
    std::string raw;
    trim_mc(name, raw);
    std::string stem = raw.substr(0, raw.find('['));
    if (table_lookup(stem.c_str(), top, side)) return;
    if (ends_with(stem, "_top")) {
        std::string stripped = stem.substr(0, stem.size() - 4);
        if (table_lookup(stripped.c_str(), top, side)) return;
    }
    std::vector<std::string> variants;
    texture_variants(stem, variants);
    for (const std::string& candidate : variants)
        if (table_lookup(candidate.c_str(), top, side)) return;
    if (!table_lookup("stone", top, side)) {
        top = 0;
        side = 0;
    }
}

static void draw_top_face(std::vector<uint8_t>& buf, int32_t width, int32_t height, int32_t cx,
                          int32_t cy, uint16_t cell, int32_t span_in, uint32_t rot,
                          const float* tint, bool water) {
    int32_t span = std::max(span_in, 1);
    float half_w = (float)(TILE_W * span) / 2.0f;
    float half_h = (float)(TILE_H * span) / 2.0f;
    int32_t px_begin = cx - TILE_W * span / 2;
    int32_t px_end = cx + TILE_W * span / 2;
    for (int32_t py = cy; py < cy + TILE_H * span; py++) {
        float fy = (float)(py - cy) + 0.5f;
        for (int32_t px = px_begin; px < px_end; px++) {
            float fx = (float)(px - cx) + 0.5f;
            float u = (fx / half_w + fy / half_h) / 2.0f;
            float v = (fy / half_h - fx / half_w) / 2.0f;
            if (!(u >= 0.0f && u < 1.0f) || !(v >= 0.0f && v < 1.0f)) continue;
            size_t su, sv;
            rot_uv(u, v, rot, su, sv);
            uint8_t sample[4];
            sample_cell(cell, su, sv, sample);
            if (sample[3] == 0) continue;
            uint8_t pixel[4];
            if (water) {
                static const float WATER_TINT[3] = {63.0f / 255.0f, 118.0f / 255.0f,
                                                    228.0f / 255.0f};
                std::memcpy(pixel, sample, 4);
                recolor_water(pixel, tint ? tint : WATER_TINT, 1.0f);
                pixel[3] = (uint8_t)((float)pixel[3] * 0.6f);
            } else {
                std::memcpy(pixel, sample, 4);
                tint_pixel(pixel, tint, 1.0f);
            }
            blend_pixel(buf, width, height, px, py, pixel, water);
        }
    }
}

static void draw_side_face(std::vector<uint8_t>& buf, int32_t width, int32_t height, int32_t cx,
                           int32_t cy, int face, int32_t drop, int32_t span_in, uint16_t cell,
                           const float* tint, float factor, bool water) {
    int32_t span = std::max(span_in, 1);
    float depth = (float)(drop * SIDE_V);
    if (depth <= 0.0f) return;
    float ax = (float)cx;
    float ay = (float)(cy + TILE_H);
    float bx, by;
    if (face == 0) {
        bx = (float)(cx + TILE_W * span / 2);
        by = (float)(cy + TILE_H - TILE_H * span / 2);
    } else {
        bx = (float)(cx - TILE_W * span / 2);
        by = (float)(cy + TILE_H - TILE_H * span / 2);
    }
    int32_t min_px = (int32_t)std::floor(std::min(ax, bx));
    int32_t max_px = (int32_t)std::ceil(std::max(ax, bx));
    int32_t min_py = (int32_t)std::floor(std::min(ay, by));
    int32_t max_py = (int32_t)std::ceil(std::max(ay, by) + depth);
    for (int32_t py = min_py; py <= max_py; py++) {
        for (int32_t px = min_px; px <= max_px; px++) {
            float sx = (float)px + 0.5f;
            float sy = (float)py + 0.5f;
            float u = (sx - ax) / (bx - ax);
            if (!(u >= 0.0f && u < 1.0f)) continue;
            float edge = ay + u * (by - ay);
            if (sy < edge) continue;
            float v = std::fmod((sy - edge) / (float)SIDE_V, 1.0f);
            if (v < 0.0f) v += 1.0f;
            uint8_t sample[4];
            sample_cell(cell, (size_t)(u * 16.0f), (size_t)(v * 16.0f), sample);
            if (sample[3] == 0) continue;
            uint8_t pixel[4];
            if (water) {
                static const float WATER_TINT[3] = {63.0f / 255.0f, 118.0f / 255.0f,
                                                    228.0f / 255.0f};
                std::memcpy(pixel, sample, 4);
                recolor_water(pixel, tint ? tint : WATER_TINT, factor);
                pixel[3] = (uint8_t)((float)pixel[3] * 0.6f);
            } else {
                std::memcpy(pixel, sample, 4);
                tint_pixel(pixel, tint, factor);
            }
            blend_pixel(buf, width, height, px, py, pixel, water);
        }
    }
}

struct RegionWanted {
    int32_t rx, rz;
    std::vector<std::pair<int32_t, int32_t>> chunks;
};

static void needed_regions(int32_t min_x, int32_t min_z, int32_t max_x, int32_t max_z,
                           int32_t step, std::vector<RegionWanted>& out) {
    std::set<std::array<int32_t, 4>> needed;
    int32_t real_step = std::max(step, 1);
    for (int64_t wx = min_x; wx <= (int64_t)max_x; wx += real_step) {
        for (int64_t wz = min_z; wz <= (int64_t)max_z; wz += real_step) {
            int32_t cx = (int32_t)(wx >> 4);
            int32_t cz = (int32_t)(wz >> 4);
            needed.insert({(int32_t)(cx >> 5), (int32_t)(cz >> 5), cx & 31, cz & 31});
        }
    }
    std::map<std::pair<int32_t, int32_t>, std::vector<std::pair<int32_t, int32_t>>> by_region;
    for (const auto& item : needed)
        by_region[{item[0], item[1]}].push_back({item[2], item[3]});
    out.clear();
    out.reserve(by_region.size());
    for (const auto& item : by_region)
        out.push_back({item.first.first, item.first.second, item.second});
}

static bool read_file_bytes(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    file.seekg(0, std::ios::end);
    std::streamoff size = file.tellg();
    if (size < 0) return false;
    out.resize((size_t)size);
    file.seekg(0, std::ios::beg);
    if (size > 0) file.read((char*)out.data(), size);
    return file.good() || size == 0;
}

static void collect_grid_columns(const SectionsMap& sections_map,
                                 const std::vector<std::pair<int32_t, int32_t>>& cells,
                                 NameTables& tables, bool top_only,
                                 std::vector<FullColumn>& out) {
    for (const auto& cell : cells) {
        int32_t wx = cell.first, wz = cell.second;
        int32_t cx = wx >> 4, cz = wz >> 4;
        auto it = sections_map.find({(int32_t)(cx >> 5), (int32_t)(cz >> 5), cx & 31, cz & 31});
        if (it == sections_map.end()) continue;
        size_t lx = (size_t)(wx & 15), lz = (size_t)(wz & 15);
        FullColumn column;
        column.bx = wx;
        column.bz = wz;
        bool stop = false;
        for (const SectionBlocks& section : it->second) {
            if (stop) break;
            if (section.air_only) continue;
            for (int yy = 15; yy >= 0; yy--) {
                size_t palette_index;
                if (!section.block_full(lx, (size_t)yy, lz, &palette_index)) continue;
                std::string base;
                trim_mc(section.palette[palette_index], base);
                if (base == "air" || base == "cave_air" || base == "void_air") continue;
                if (is_vegetation(base)) continue;
                uint16_t id = tables.name_id(section.palette[palette_index]);
                uint16_t props_id = tables.props_id(section.props[palette_index]);
                column.push((int64_t)section.y * 16 + yy, id, props_id);
                if (top_only || column.len() >= COLUMN_CAP) {
                    stop = true;
                    break;
                }
            }
        }
        if (column.len() > 0) out.push_back(std::move(column));
    }
}

static void collect_columns_parallel(const SectionsMap& sections_map,
                                     const std::vector<std::pair<int32_t, int32_t>>& cells,
                                     NameTables& tables, bool top_only, uint32_t workers,
                                     std::vector<FullColumn>& out) {
    if (workers <= 1 || cells.size() < 8192) {
        collect_grid_columns(sections_map, cells, tables, top_only, out);
        return;
    }
    size_t per_worker = (cells.size() + workers - 1) / workers;
    struct Local {
        std::vector<FullColumn> columns;
        NameTables tables;
    };
    size_t thread_count = (cells.size() + per_worker - 1) / per_worker;
    std::vector<Local> locals(thread_count);
    std::vector<std::thread> threads;
    for (size_t index = 0; index < thread_count; index++) {
        size_t start = index * per_worker;
        size_t end = std::min(start + per_worker, cells.size());
        threads.emplace_back([&, index, start, end]() {
            try {
                std::vector<std::pair<int32_t, int32_t>> group(cells.begin() + start,
                                                               cells.begin() + end);
                collect_grid_columns(sections_map, group, locals[index].tables, top_only,
                                     locals[index].columns);
            } catch (...) {
            }
        });
    }
    for (std::thread& thread : threads) thread.join();
    for (Local& local : locals) {
        std::vector<uint16_t> name_map;
        std::vector<uint16_t> props_map;
        for (const std::string& name : local.tables.names)
            name_map.push_back(tables.name_id(name));
        for (const std::string& value : local.tables.props)
            props_map.push_back(tables.props_id(value));
        for (FullColumn& column : local.columns) {
            for (size_t i = 0; i < column.len(); i++) {
                uint16_t name_id = column.block_name(i);
                uint16_t props_id = column.block_props(i);
                column.blocks[i * 2 + 1] = (uint32_t)name_map[name_id] << 16 | props_map[props_id];
            }
        }
        for (FullColumn& column : local.columns) out.push_back(std::move(column));
    }
}

static void load_region_slice(const std::string& world_dir,
                              const std::vector<RegionWanted>& by_region,
                              const std::vector<std::pair<int32_t, int32_t>>& regions,
                              SectionsMap& sections_map);

static void collect_columns_full(const std::string& world_dir, int32_t min_x, int32_t min_z,
                                 int32_t max_x, int32_t max_z, int32_t step_in, NameTables& tables,
                                 bool top_only, uint32_t workers, std::vector<FullColumn>& out) {
    int32_t step = std::max(step_in, 1);
    std::vector<RegionWanted> by_region;
    needed_regions(min_x, min_z, max_x, max_z, step, by_region);
    int32_t center_x = (int32_t)(((int64_t)min_x + max_x) / 2) >> 9;
    int32_t center_z = (int32_t)(((int64_t)min_z + max_z) / 2) >> 9;
    SectionsMap sections_map;
    std::vector<std::pair<int32_t, int32_t>> picked;
    picked.reserve(by_region.size());
    for (const RegionWanted& region : by_region) picked.push_back({region.rx, region.rz});
    std::stable_sort(picked.begin(), picked.end(), [&](const auto& a, const auto& b) {
        int64_t da = ((int64_t)a.first - center_x) * ((int64_t)a.first - center_x) +
                     ((int64_t)a.second - center_z) * ((int64_t)a.second - center_z);
        int64_t db = ((int64_t)b.first - center_x) * ((int64_t)b.first - center_x) +
                     ((int64_t)b.second - center_z) * ((int64_t)b.second - center_z);
        return da < db;
    });
    if (picked.size() > (size_t)MAX_REGIONS) picked.resize(MAX_REGIONS);
    uint32_t load_workers = std::min(workers, (uint32_t)std::max(picked.size(), (size_t)1));
    if (load_workers <= 1) {
        load_region_slice(world_dir, by_region, picked, sections_map);
    } else {
        size_t per_worker = (picked.size() + load_workers - 1) / load_workers;
        struct Local {
            SectionsMap map;
        };
        std::vector<Local> locals;
        std::mutex locals_mutex;
        std::vector<std::thread> threads;
        for (size_t start = 0; start < picked.size(); start += per_worker) {
            size_t end = std::min(start + per_worker, picked.size());
            threads.emplace_back([&, start, end]() {
                Local local;
                try {
                    load_region_slice(world_dir, by_region,
                                      std::vector<std::pair<int32_t, int32_t>>(
                                          picked.begin() + start, picked.begin() + end),
                                      local.map);
                } catch (...) {
                }
                std::lock_guard<std::mutex> lock(locals_mutex);
                locals.push_back(std::move(local));
            });
        }
        for (std::thread& thread : threads) thread.join();
        for (Local& local : locals)
            for (auto& item : local.map)
                sections_map.emplace(item.first, std::move(item.second));
    }
    std::vector<std::pair<int32_t, int32_t>> cells;
    for (int64_t wx = min_x; wx <= (int64_t)max_x; wx += step)
        for (int64_t wz = min_z; wz <= (int64_t)max_z; wz += step)
            cells.push_back({(int32_t)wx, (int32_t)wz});
    collect_columns_parallel(sections_map, cells, tables, top_only, workers, out);
}

static void load_region_slice(const std::string& world_dir,
                              const std::vector<RegionWanted>& by_region,
                              const std::vector<std::pair<int32_t, int32_t>>& regions,
                              SectionsMap& sections_map) {
    for (const auto& region : regions) {
        int32_t rx = region.first, rz = region.second;
        const RegionWanted* wanted = nullptr;
        for (const RegionWanted& item : by_region)
            if (item.rx == rx && item.rz == rz) {
                wanted = &item;
                break;
            }
        if (!wanted) continue;
        fs::path dir = fs::u8path(world_dir);
        std::vector<uint8_t> bytes;
        if (!read_file_bytes(dir / "region" /
                             ("r." + std::to_string(rx) + "." + std::to_string(rz) + ".mca"),
                             bytes))
            continue;
        const std::vector<std::pair<int32_t, int32_t>>& chunk_list = wanted->chunks;
        auto load_one = [&](const std::pair<int32_t, int32_t>& chunk, SectionsMap& target) {
            std::vector<SectionBlocks> sections;
            if (load_chunk_sections(bytes.data(), bytes.size(), chunk.first, chunk.second,
                                    sections))
                target[{rx, rz, chunk.first, chunk.second}] = std::move(sections);
        };
        if (chunk_list.size() <= 3) {
            for (const auto& chunk : chunk_list) load_one(chunk, sections_map);
            continue;
        }
        size_t per_group = (chunk_list.size() + 3) / 4;
        struct Local {
            SectionsMap map;
        };
        std::vector<Local> locals;
        std::mutex locals_mutex;
        std::vector<std::thread> threads;
        for (size_t start = 0; start < chunk_list.size(); start += per_group) {
            size_t end = std::min(start + per_group, chunk_list.size());
            threads.emplace_back([&, start, end]() {
                Local local;
                try {
                    for (size_t i = start; i < end; i++) load_one(chunk_list[i], local.map);
                } catch (...) {
                }
                std::lock_guard<std::mutex> lock(locals_mutex);
                locals.push_back(std::move(local));
            });
        }
        for (std::thread& thread : threads) thread.join();
        for (Local& local : locals)
            for (auto& item : local.map) sections_map.emplace(item.first, std::move(item.second));
    }
}

static void pack_columns(const NameTables& tables, const std::vector<FullColumn>& columns,
                         std::vector<uint8_t>& out) {
    auto put_u16 = [&](std::vector<uint8_t>& buf, uint16_t value) {
        buf.push_back((uint8_t)(value & 0xFF));
        buf.push_back((uint8_t)(value >> 8));
    };
    auto put_u32 = [&](std::vector<uint8_t>& buf, uint32_t value) {
        for (int i = 0; i < 4; i++) buf.push_back((uint8_t)(value >> (i * 8)));
    };
    out.clear();
    put_u32(out, (uint32_t)tables.names.size());
    for (const std::string& name : tables.names) {
        put_u16(out, (uint16_t)std::min(name.size(), (size_t)65535));
        out.insert(out.end(), name.begin(), name.begin() +
                   std::min(name.size(), (size_t)65535));
    }
    put_u32(out, (uint32_t)tables.props.size());
    for (const std::string& value : tables.props) {
        put_u16(out, (uint16_t)std::min(value.size(), (size_t)65535));
        out.insert(out.end(), value.begin(), value.begin() +
                   std::min(value.size(), (size_t)65535));
    }
    put_u32(out, (uint32_t)columns.size());
    for (const FullColumn& column : columns) {
        put_u32(out, (uint32_t)column.bx);
        put_u32(out, (uint32_t)column.bz);
        put_u32(out, (uint32_t)column.len());
        for (size_t i = 0; i < column.len(); i++) {
            put_u32(out, (uint32_t)column.block_y(i));
            put_u16(out, column.block_name(i));
            put_u16(out, column.block_props(i));
        }
    }
}

struct PackedWorld {
    std::vector<std::string> names;
    std::vector<std::string> props;
    std::vector<FullColumn> columns;
    std::unordered_map<uint64_t, size_t> index;
    int32_t step = 1;
    size_t total_blocks = 0;
};

struct WpRendered {
    std::vector<uint8_t> buf;
    int32_t width = 0;
    int32_t height = 0;
    bool has_focus = false;
    int32_t focus[4] = {0, 0, 0, 0};
    bool has_spawn = false;
    int32_t spawn[2] = {0, 0};
    uint64_t top_faces = 0;
    uint64_t side_faces = 0;
};

static bool unpack_packed(const uint8_t* p, size_t n, PackedWorld& out) {
    size_t pos = 0;
    auto get_u16 = [&](uint16_t& value) -> bool {
        if (pos + 2 > n) return false;
        value = (uint16_t)(p[pos] | (p[pos + 1] << 8));
        pos += 2;
        return true;
    };
    auto get_u32 = [&](uint32_t& value) -> bool {
        if (pos + 4 > n) return false;
        value = (uint32_t)p[pos] | ((uint32_t)p[pos + 1] << 8) | ((uint32_t)p[pos + 2] << 16) |
                ((uint32_t)p[pos + 3] << 24);
        pos += 4;
        return true;
    };
    uint32_t name_count;
    if (!get_u32(name_count)) return false;
    for (uint32_t i = 0; i < name_count; i++) {
        uint16_t len;
        if (!get_u16(len) || pos + len > n) return false;
        out.names.emplace_back((const char*)p + pos, len);
        pos += len;
    }
    uint32_t props_count;
    if (!get_u32(props_count)) return false;
    for (uint32_t i = 0; i < props_count; i++) {
        uint16_t len;
        if (!get_u16(len) || pos + len > n) return false;
        out.props.emplace_back((const char*)p + pos, len);
        pos += len;
    }
    uint32_t column_count;
    if (!get_u32(column_count)) return false;
    out.columns.reserve(column_count);
    for (uint32_t i = 0; i < column_count; i++) {
        uint32_t bx, bz, count;
        if (!get_u32(bx) || !get_u32(bz) || !get_u32(count)) return false;
        FullColumn column;
        column.bx = (int32_t)bx;
        column.bz = (int32_t)bz;
        if (pos + (size_t)count * 8 > n) return false;
        for (uint32_t b = 0; b < count; b++) {
            uint32_t y;
            uint16_t name_id, props_id;
            if (!get_u32(y) || !get_u16(name_id) || !get_u16(props_id)) return false;
            if (name_id >= out.names.size() || props_id >= out.props.size()) return false;
            column.blocks.push_back(y);
            column.blocks.push_back((uint32_t)name_id << 16 | props_id);
        }
        out.columns.push_back(std::move(column));
    }
    return true;
}

static void build_full_columns(PackedWorld& world) {
    std::stable_sort(world.columns.begin(), world.columns.end(),
                     [](const FullColumn& a, const FullColumn& b) {
                         int32_t ka = a.bx + a.bz, kb = b.bx + b.bz;
                         if (ka != kb) return ka < kb;
                         return a.bx < b.bx;
                     });
    for (size_t i = 0; i < world.columns.size(); i++) {
        FullColumn& column = world.columns[i];
        world.index.emplace(((uint64_t)(uint32_t)column.bx << 32) | (uint32_t)column.bz, i);
        world.total_blocks += column.len();
    }
}

static void render_map_png(PackedWorld& world, int32_t spawn_x, int32_t spawn_z, int32_t win_x0,
                           int32_t win_z0, int32_t win_w, int32_t block_px, WpRendered& out) {
    int32_t size = std::max(win_w, 1) * block_px;
    out.buf.assign((size_t)size * (size_t)size * 4, 0);
    for (size_t i = 0; i + 3 < out.buf.size(); i += 4)
        std::memcpy(&out.buf[i], MAP_BG, 4);
    std::unordered_map<uint64_t, std::vector<uint8_t>> tile_cache;
    int32_t min_y = 0;
    int32_t max_y = min_y + 1;
    bool first_y = true;
    for (const FullColumn& column : world.columns) {
        int32_t y = column.block_y(0);
        if (first_y) {
            min_y = y;
            max_y = y;
            first_y = false;
        } else {
            min_y = std::min(min_y, y);
            max_y = std::max(max_y, y);
        }
    }
    int32_t span_y = std::max(max_y - min_y, 1);
    bool has_focus = false;
    int32_t focus[4] = {0, 0, 0, 0};
    for (const FullColumn& column : world.columns) {
        int32_t y = column.block_y(0);
        uint16_t id = column.block_name(0);
        uint16_t props_id = column.block_props(0);
        float rel = (float)(y - min_y) / (float)span_y;
        float factor = 0.7f + 0.3f * rel;
        const std::string& name = world.names[id];
        uint16_t top_base, side_cell;
        texture_cells(name, top_base, side_cell);
        std::string props;
        if (props_id < world.props.size()) props = world.props[props_id];
        uint16_t top;
        uint32_t rot;
        if (horizontal_axis(props)) {
            top = side_cell;
            rot = 0;
        } else {
            top = top_base;
            rot = rotation_quarters(props);
        }
        float tint[3];
        bool has_tint;
        tint_for(name, has_tint, tint);
        const float* tint_ptr = has_tint ? tint : nullptr;
        std::string base;
        trim_mc(name, base);
        bool water = base.find("water") != std::string::npos;
        int32_t x0 = (column.bx - win_x0) * block_px;
        int32_t z0 = (column.bz - win_z0) * block_px;
        int32_t tile_w = std::max(world.step, 1) * block_px;
        if (!water) {
            if (!has_focus) {
                focus[0] = x0;
                focus[1] = z0;
                focus[2] = x0 + tile_w;
                focus[3] = z0 + tile_w;
                has_focus = true;
            } else {
                focus[0] = std::min(focus[0], x0);
                focus[1] = std::min(focus[1], z0);
                focus[2] = std::max(focus[2], x0 + tile_w);
                focus[3] = std::max(focus[3], z0 + tile_w);
            }
        }
        size_t span = (size_t)std::max(world.step, 1);
        size_t tile = span * (size_t)block_px;
        static const float WATER_TINT[3] = {63.0f / 255.0f, 118.0f / 255.0f, 228.0f / 255.0f};
        auto make_tile = [&](std::vector<uint8_t>& data) {
            data.assign(tile * tile * 4, 0);
            for (size_t i = 0; i + 3 < data.size(); i += 4)
                std::memcpy(&data[i], MAP_BG, 4);
            for (size_t ty = 0; ty < tile; ty++) {
                for (size_t tx = 0; tx < tile; tx++) {
                    size_t su, sv;
                    rot16(tx / span, ty / span, rot, su, sv);
                    uint8_t sample[4];
                    sample_cell(top, su, sv, sample);
                    uint8_t pixel[4];
                    if (water) {
                        std::memcpy(pixel, sample, 4);
                        recolor_water(pixel, has_tint ? tint : WATER_TINT, factor);
                        pixel[3] = 255;
                    } else {
                        std::memcpy(pixel, sample, 4);
                        tint_pixel(pixel, tint_ptr, factor);
                    }
                    if (pixel[3] == 0) continue;
                    blend_pixel(data, (int32_t)tile, (int32_t)tile, (int32_t)tx, (int32_t)ty,
                                pixel, water);
                }
            }
        };
        bool inside = x0 >= 0 && z0 >= 0 && (int64_t)x0 + (int64_t)tile <= (int64_t)size &&
                      (int64_t)z0 + (int64_t)tile <= (int64_t)size;
        if (inside) {
            uint8_t quantized = (uint8_t)std::min((float)std::round(factor * 16.0f), 255.0f);
            uint64_t key = (uint64_t)id | ((uint64_t)props_id << 16) | ((uint64_t)rot << 32) |
                           ((uint64_t)quantized << 56);
            auto cached = tile_cache.find(key);
            if (cached == tile_cache.end()) {
                std::vector<uint8_t> data;
                make_tile(data);
                if (tile_cache.size() < 8192) tile_cache.emplace(key, data);
                cached = tile_cache.emplace_hint(tile_cache.end(), std::move(key), std::move(data));
                cached = tile_cache.find(key);
            }
            const std::vector<uint8_t>& tile_data = cached->second;
            for (size_t ty = 0; ty < tile; ty++) {
                size_t src = ty * tile * 4;
                size_t dst = ((size_t)(z0 + ty) * (size_t)size + (size_t)x0) * 4;
                std::memcpy(&out.buf[dst], &tile_data[src], tile * 4);
            }
        } else {
            for (size_t ty = 0; ty < tile; ty++) {
                for (size_t tx = 0; tx < tile; tx++) {
                    size_t su, sv;
                    rot16(tx / span, ty / span, rot, su, sv);
                    uint8_t sample[4];
                    sample_cell(top, su, sv, sample);
                    uint8_t pixel[4];
                    if (water) {
                        std::memcpy(pixel, sample, 4);
                        recolor_water(pixel, has_tint ? tint : WATER_TINT, factor);
                        pixel[3] = 255;
                    } else {
                        std::memcpy(pixel, sample, 4);
                        tint_pixel(pixel, tint_ptr, factor);
                    }
                    if (pixel[3] == 0) continue;
                    blend_pixel(out.buf, size, size, x0 + (int32_t)tx, z0 + (int32_t)ty, pixel,
                                water);
                }
            }
        }
    }
    out.width = size;
    out.height = size;
    out.has_focus = has_focus;
    if (has_focus) std::memcpy(out.focus, focus, sizeof(focus));
    out.has_spawn = true;
    out.spawn[0] = (spawn_x - win_x0) * block_px;
    out.spawn[1] = (spawn_z - win_z0) * block_px;
    out.top_faces = world.columns.size();
    out.side_faces = 0;
}

static int32_t cy_of(int32_t bx, int32_t bz, int32_t y) {
    return (bx + bz) * TILE_H / 2 - y * SIDE_V;
}

static bool column_has_y(const FullColumn& column, int32_t y) {
    size_t lo = 0, hi = column.len();
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (column.block_y(mid) > y) lo = mid + 1;
        else hi = mid;
    }
    return lo < column.len() && column.block_y(lo) == y;
}

static void render_iso_png(PackedWorld& world, WpRendered& out) {
    int32_t min_cx = 0;
    int32_t max_cx = 0;
    bool first_cx = true;
    for (const FullColumn& column : world.columns) {
        int32_t cx = (column.bx - column.bz) * TILE_W / 2;
        if (first_cx) {
            min_cx = cx;
            max_cx = cx;
            first_cx = false;
        } else {
            min_cx = std::min(min_cx, cx);
            max_cx = std::max(max_cx, cx);
        }
    }
    int32_t min_cy = INT32_MAX;
    int32_t max_bottom = 0;
    bool has_focus = false;
    int32_t focus[4] = {0, 0, 0, 0};
    for (const FullColumn& column : world.columns) {
        int32_t cx = (column.bx - column.bz) * TILE_W / 2 - min_cx + MARGIN + TILE_W / 2;
        for (size_t i = 0; i < column.len(); i++) {
            int32_t y = column.block_y(i);
            int32_t cy = cy_of(column.bx, column.bz, y);
            min_cy = std::min(min_cy, cy);
            max_bottom = std::max(max_bottom, cy + TILE_H * (int32_t)world.step + SIDE_V);
            const std::string& name = world.names[column.block_name(i)];
            std::string base;
            trim_mc(name, base);
            if (base.find("water") == std::string::npos) {
                int32_t fx0 = cx - TILE_W / 2;
                int32_t fy1 = cy + TILE_H + SIDE_V;
                if (!has_focus) {
                    focus[0] = fx0;
                    focus[1] = cy;
                    focus[2] = fx0 + TILE_W;
                    focus[3] = fy1;
                    has_focus = true;
                } else {
                    focus[0] = std::min(focus[0], fx0);
                    focus[1] = std::min(focus[1], cy);
                    focus[2] = std::max(focus[2], fx0 + TILE_W);
                    focus[3] = std::max(focus[3], fy1);
                }
            }
        }
    }
    if (min_cy == INT32_MAX) return;
    int32_t width = max_cx - min_cx + TILE_W * (int32_t)world.step + MARGIN * 2;
    int32_t height = max_bottom - min_cy + MARGIN * 2;
    out.buf.assign((size_t)width * (size_t)height * 4, 0);
    for (const FullColumn& column : world.columns) {
        int32_t cx = (column.bx - column.bz) * TILE_W / 2 - min_cx + MARGIN + TILE_W / 2;
        for (size_t i = 0; i < column.len(); i++) {
            int32_t y = column.block_y(i);
            int32_t cy = cy_of(column.bx, column.bz, y) - min_cy + MARGIN;
            const std::string& name = world.names[column.block_name(i)];
            uint16_t top_base, side_cell;
            texture_cells(name, top_base, side_cell);
            std::string props;
            if (column.block_props(i) < world.props.size()) props = world.props[column.block_props(i)];
            uint32_t rot = rotation_quarters(props);
            std::string axis;
            bool has_axis = props_value(props, "axis", axis);
            bool axis_horizontal = has_axis && (axis == "x" || axis == "z");
            uint16_t top_cell = axis_horizontal ? side_cell : top_base;
            auto face_cell = [&](int face) -> uint16_t {
                if ((axis == "x" && face == 0) || (axis == "z" && face == 1)) return top_base;
                return side_cell;
            };
            float tint[3];
            bool has_tint;
            tint_for(name, has_tint, tint);
            const float* tint_ptr = has_tint ? tint : nullptr;
            std::string base;
            trim_mc(name, base);
            bool water = base.find("water") != std::string::npos;
            bool occupied_above = i > 0 && column.block_y(i - 1) == y + 1;
            if (!occupied_above) {
                out.top_faces++;
                draw_top_face(out.buf, width, height, cx, cy, top_cell, world.step, rot,
                              tint_ptr, water);
            }
            const int32_t offsets[2][2] = {{world.step, 0}, {0, world.step}};
            const float factors[2] = {0.78f, 0.62f};
            for (int face = 0; face < 2; face++) {
                int32_t dx = offsets[face][0], dz = offsets[face][1];
                auto it = world.index.find(
                    ((uint64_t)(uint32_t)(column.bx + dx) << 32) | (uint32_t)(column.bz + dz));
                bool exposed = it == world.index.end() ||
                               !column_has_y(world.columns[it->second], y);
                if (exposed) {
                    out.side_faces++;
                    draw_side_face(out.buf, width, height, cx, cy, face, 1, world.step,
                                   face_cell(face), tint_ptr, factors[face], water);
                }
            }
        }
    }
    out.width = width;
    out.height = height;
    out.has_focus = has_focus;
    if (has_focus) std::memcpy(out.focus, focus, sizeof(focus));
    out.has_spawn = false;
}

static uint32_t png_crc32(uint32_t crc, const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool ready = false;
    static std::mutex once;
    if (!ready) {
        std::lock_guard<std::mutex> lock(once);
        if (!ready) {
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t c = i;
                for (int b = 0; b < 8; b++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                table[i] = c;
            }
            ready = true;
        }
    }
    crc ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

static void put_chunk(std::vector<uint8_t>& out, const char* type, const uint8_t* data,
                      size_t len) {
    uint32_t length = (uint32_t)len;
    for (int i = 3; i >= 0; i--) out.push_back((uint8_t)(length >> (i * 8)));
    size_t type_pos = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data, data + len);
    uint32_t crc = png_crc32(0, out.data() + type_pos, len + 4);
    for (int i = 3; i >= 0; i--) out.push_back((uint8_t)(crc >> (i * 8)));
}

static void apply_filter(int type, const uint8_t* row, const uint8_t* prev, uint8_t* out,
                         size_t len, int bpp) {
    out[0] = (uint8_t)type;
    for (size_t i = 0; i < len; i++) {
        int x = row[i];
        int a = i >= (size_t)bpp ? row[i - bpp] : 0;
        int b = prev ? prev[i] : 0;
        int c = prev && i >= (size_t)bpp ? prev[i - bpp] : 0;
        int value;
        switch (type) {
            case 1: value = x - a; break;
            case 2: value = x - b; break;
            case 3: value = x - (a + b) / 2; break;
            case 4: {
                int p = a + b - c;
                int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                value = x - (pa <= pb && pa <= pc ? a : (pb <= pc ? b : c));
                break;
            }
            default: value = x; break;
        }
        out[i + 1] = (uint8_t)value;
    }
}

static uint64_t filter_cost(const uint8_t* row, size_t len) {
    uint64_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        int v = (int8_t)row[i];
        sum += (uint64_t)(v < 0 ? -v : v);
    }
    return sum;
}

static bool encode_png(const uint8_t* rgba, uint32_t width, uint32_t height,
                       std::vector<uint8_t>& out) {
    out.clear();
    if (!rgba || width == 0 || height == 0) return false;
    static const uint8_t SIGNATURE[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    out.insert(out.end(), SIGNATURE, SIGNATURE + 8);
    size_t stride = (size_t)width * 4;
    std::vector<uint8_t> ihdr(13);
    ihdr[0] = (uint8_t)(width >> 24);
    ihdr[1] = (uint8_t)(width >> 16);
    ihdr[2] = (uint8_t)(width >> 8);
    ihdr[3] = (uint8_t)width;
    ihdr[4] = (uint8_t)(height >> 24);
    ihdr[5] = (uint8_t)(height >> 16);
    ihdr[6] = (uint8_t)(height >> 8);
    ihdr[7] = (uint8_t)height;
    ihdr[8] = 8;
    ihdr[9] = 6;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    put_chunk(out, "IHDR", ihdr.data(), ihdr.size());
    std::vector<uint8_t> raw((stride + 1) * (size_t)height);
    std::vector<uint8_t> filtered((stride + 1) * 5);
    const uint8_t* prev = nullptr;
    for (uint32_t y = 0; y < height; y++) {
        const uint8_t* row = rgba + (size_t)y * stride;
        uint8_t best_type = 0;
        uint64_t best_cost = UINT64_MAX;
        size_t best_offset = 0;
        for (int type = 0; type < 5; type++) {
            apply_filter(type, row, prev, filtered.data() + type * (stride + 1), stride, 4);
            uint64_t cost = filter_cost(filtered.data() + type * (stride + 1) + 1, stride);
            if (cost < best_cost) {
                best_cost = cost;
                best_type = (uint8_t)type;
                best_offset = type * (stride + 1);
            }
        }
        std::memcpy(&raw[(size_t)y * (stride + 1)], filtered.data() + best_offset, stride + 1);
        prev = row;
    }
    size_t compressed_len = 0;
    void* compressed = tdefl_compress_mem_to_heap(
        raw.data(), raw.size(), &compressed_len,
        TDEFL_WRITE_ZLIB_HEADER | TDEFL_COMPUTE_ADLER32 | TDEFL_GREEDY_PARSING_FLAG);
    if (!compressed || compressed_len == 0) {
        mz_free(compressed);
        return false;
    }
    put_chunk(out, "IDAT", (const uint8_t*)compressed, compressed_len);
    mz_free(compressed);
    put_chunk(out, "IEND", nullptr, 0);
    return true;
}

extern "C" {

int wp_init(const uint8_t* atlas, uint64_t atlas_len, int32_t atlas_width) {
    try {
        if (!atlas || atlas_len == 0 || atlas_width <= 0) return -1;
        g_atlas.rgba.assign(atlas, atlas + atlas_len);
        g_atlas.width = atlas_width;
        return 0;
    } catch (...) {
        return -1;
    }
}

int wp_collect(const char* world_dir, int32_t min_x, int32_t min_z, int32_t max_x, int32_t max_z,
               int32_t step, int32_t top_only, uint32_t workers, uint8_t** out_buf,
               uint64_t* out_len, uint64_t* out_columns, uint64_t* out_blocks, char* err,
               uint32_t err_len) {
    if (err && err_len) err[0] = 0;
    if (!world_dir || !out_buf || !out_len || !out_columns || !out_blocks) return -1;
    *out_buf = nullptr;
    *out_len = 0;
    *out_columns = 0;
    *out_blocks = 0;
    try {
        NameTables tables;
        std::vector<FullColumn> columns;
        collect_columns_full(world_dir, min_x, min_z, max_x, max_z, step, tables, top_only != 0,
                             workers, columns);
        std::vector<uint8_t> packed;
        pack_columns(tables, columns, packed);
        uint8_t* buffer = (uint8_t*)std::malloc(packed.empty() ? 1 : packed.size());
        if (!buffer) return -1;
        if (!packed.empty()) std::memcpy(buffer, packed.data(), packed.size());
        *out_buf = buffer;
        *out_len = packed.size();
        *out_columns = columns.size();
        uint64_t blocks = 0;
        for (const FullColumn& column : columns) blocks += column.len();
        *out_blocks = blocks;
        return 0;
    } catch (...) {
        if (err && err_len) std::snprintf(err, err_len, "world collect failed");
        return -1;
    }
}

int wp_render(int32_t mode, const uint8_t* packed, uint64_t packed_len, int32_t step,
              int32_t spawn_x, int32_t spawn_z, int32_t win_x0, int32_t win_z0, int32_t win_w,
              int32_t block_px, WpRenderedOut* out, char* err, uint32_t err_len) {
    if (err && err_len) err[0] = 0;
    if (!out) return -1;
    std::memset(out, 0, sizeof(*out));
    try {
        PackedWorld world;
        if (!unpack_packed(packed, (size_t)packed_len, world)) return -2;
        world.step = std::max(step, 1);
        build_full_columns(world);
        WpRendered rendered;
        if (mode == 0)
            render_map_png(world, spawn_x, spawn_z, win_x0, win_z0, win_w, block_px, rendered);
        else
            render_iso_png(world, rendered);
        uint8_t* buffer = (uint8_t*)std::malloc(rendered.buf.empty() ? 1 : rendered.buf.size());
        if (!buffer) return -1;
        if (!rendered.buf.empty())
            std::memcpy(buffer, rendered.buf.data(), rendered.buf.size());
        out->rgba = buffer;
        out->rgba_len = rendered.buf.size();
        out->width = rendered.width;
        out->height = rendered.height;
        out->has_focus = rendered.has_focus ? 1 : 0;
        out->fx0 = rendered.focus[0];
        out->fy0 = rendered.focus[1];
        out->fx1 = rendered.focus[2];
        out->fy1 = rendered.focus[3];
        out->has_spawn = rendered.has_spawn ? 1 : 0;
        out->spawn_x = rendered.spawn[0];
        out->spawn_y = rendered.spawn[1];
        out->top_faces = rendered.top_faces;
        out->side_faces = rendered.side_faces;
        return 0;
    } catch (...) {
        if (err && err_len) std::snprintf(err, err_len, "render failed");
        return -1;
    }
}

int wp_encode_png(const uint8_t* rgba, uint32_t width, uint32_t height, uint8_t** out_buf,
                  uint64_t* out_len, char* err, uint32_t err_len) {
    if (err && err_len) err[0] = 0;
    if (!out_buf || !out_len) return -1;
    *out_buf = nullptr;
    *out_len = 0;
    try {
        std::vector<uint8_t> png;
        if (!encode_png(rgba, width, height, png)) return -1;
        uint8_t* buffer = (uint8_t*)std::malloc(png.empty() ? 1 : png.size());
        if (!buffer) return -1;
        if (!png.empty()) std::memcpy(buffer, png.data(), png.size());
        *out_buf = buffer;
        *out_len = png.size();
        return 0;
    } catch (...) {
        if (err && err_len) std::snprintf(err, err_len, "png encode failed");
        return -1;
    }
}

void wp_free(void* ptr) { std::free(ptr); }

}  // extern "C"
