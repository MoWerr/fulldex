// FullDex 3DS emulator: what the field tools need from the player's own cart image (a decrypted .3ds / .cci, or a .cxi),
// read once: each species' level-up moves (RELEARN), which machines it can use (TMs from the bag) and the machines' moves
// from the game's code. After PokeDaisy 1.7.2-beta.1's RomFs / Gen6Text.garcFiles / Gen6Dex / Gen6Code (GPL-3.0): the
// NCSD's first NCCH, its RomFS (IVFC level 3) files by path, GARC archives' files, and its ExeFS's .code (BLZ-packed or
// not) searched for the machines' list by its contents.
#pragma once
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <filesystem>

namespace Cart3ds
{
inline uint32_t U32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

enum Family { F_NONE, F_XY, F_ORAS, F_SM };
inline Family FamilyOf(uint64_t id)
{
    switch (id)
    {
    case 0x0004000000055D00ull: case 0x0004000000055E00ull: return F_XY;
    case 0x000400000011C400ull: case 0x000400000011C500ull: return F_ORAS;
    case 0x0004000000164800ull: case 0x0004000000175E00ull: case 0x00040000001B5000ull: case 0x00040000001B5100ull: return F_SM;
    default: return F_NONE;
    }
}

struct Image
{
    std::ifstream f;
    uint64_t ncch = 0, level3 = 0, data = 0;
    std::vector<uint8_t> dirs, files;
    bool ok = false;
    std::vector<uint8_t> Read(uint64_t at, size_t n)
    {
        std::vector<uint8_t> b(n);
        f.clear();
        f.seekg((std::streamoff)at);
        if (!f.read((char*)b.data(), (std::streamsize)n)) b.clear();
        return b;
    }
    bool Open(const std::string& path)
    {
        f.open(std::filesystem::u8path(path), std::ios::binary);
        if (!f) return false;
        std::vector<uint8_t> h = Read(0, 0x200);
        if (h.size() < 0x200) return false;
        const bool bare = !memcmp(&h[0x100], "NCCH", 4);
        if (!bare && memcmp(&h[0x100], "NCSD", 4)) return false;
        ncch = bare ? 0 : (uint64_t)U32(&h[0x120]) * 0x200;
        std::vector<uint8_t> n = Read(ncch, 0x200);
        if (n.size() < 0x200 || memcmp(&n[0x100], "NCCH", 4)) return false;
        const uint64_t romfs = ncch + (uint64_t)U32(&n[0x1B0]) * 0x200;
        std::vector<uint8_t> iv = Read(romfs, 0x60);
        if (iv.size() < 0x60 || memcmp(iv.data(), "IVFC", 4)) return false;
        const uint64_t master = U32(&iv[8]), block = 1ull << U32(&iv[0x4C]);
        level3 = romfs + (0x60 + master + block - 1) / block * block;
        std::vector<uint8_t> l3 = Read(level3, 0x28);
        if (l3.size() < 0x28) return false;
        dirs = Read(level3 + U32(&l3[0x0C]), U32(&l3[0x10]));
        files = Read(level3 + U32(&l3[0x1C]), U32(&l3[0x20]));
        data = level3 + U32(&l3[0x24]);
        ok = !dirs.empty() && !files.empty();
        return ok;
    }
    static std::string Name(const std::vector<uint8_t>& meta, uint32_t o, uint32_t lenOff)
    {
        const uint32_t len = U32(&meta[o + lenOff]);
        std::string s;
        for (uint32_t i = 0; i + 1 < len && o + lenOff + 4 + i + 1 < meta.size(); i += 2) s += (char)meta[o + lenOff + 4 + i];
        return s;
    }
    // (a RomFS file by its path, "a/0/1/7", whole)
    std::vector<uint8_t> File(const std::string& path)
    {
        if (!ok) return {};
        uint32_t dir = 0;
        size_t from = 0;
        while (true)
        {
            const size_t slash = path.find('/', from);
            const std::string part = path.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
            if (slash == std::string::npos)
            {
                for (uint32_t file = U32(&dirs[dir + 0x0C]); file != 0xFFFFFFFF; file = U32(&files[file + 0x04]))
                    if (Name(files, file, 0x1C) == part)
                    {
                        uint64_t off = U32(&files[file + 0x08]) | ((uint64_t)U32(&files[file + 0x0C]) << 32);
                        uint64_t size = U32(&files[file + 0x10]) | ((uint64_t)U32(&files[file + 0x14]) << 32);
                        if (size > 64u * 1024 * 1024) return {};
                        return Read(data + off, (size_t)size);
                    }
                return {};
            }
            uint32_t child = U32(&dirs[dir + 0x08]);
            while (child != 0xFFFFFFFF && Name(dirs, child, 0x14) != part) child = U32(&dirs[child + 0x04]);
            if (child == 0xFFFFFFFF) return {};
            dir = child;
            from = slash + 1;
        }
    }
    // (the ExeFS's .code, unpacked when its extended header says it's packed)
    std::vector<uint8_t> Code()
    {
        std::vector<uint8_t> n = Read(ncch, 0x400);
        if (n.size() < 0x400) return {};
        const bool packed = (n[0x200 + 0x0D] & 1) != 0;
        const uint64_t exefs = ncch + (uint64_t)U32(&n[0x1A0]) * 0x200;
        std::vector<uint8_t> h = Read(exefs, 0x200);
        if (h.size() < 0x200) return {};
        for (int i = 0; i < 10; i++)
            if (!memcmp(&h[i * 16], ".code", 6))
            {
                std::vector<uint8_t> c = Read(exefs + 0x200 + U32(&h[i * 16 + 8]), U32(&h[i * 16 + 12]));
                return packed ? Unpack(c) : c;
            }
        return {};
    }
    // (the backward LZ the 3DS packs code with)
    static std::vector<uint8_t> Unpack(std::vector<uint8_t> in)
    {
        if (in.size() < 8) return {};
        const uint32_t n = (uint32_t)in.size();
        const uint32_t topBottom = U32(&in[n - 8]), add = U32(&in[n - 4]);
        std::vector<uint8_t> out(in);
        out.resize((size_t)n + add);
        uint32_t src = n - (topBottom >> 24), dst = n + add;
        const uint32_t end = n - (topBottom & 0xFFFFFF);
        while (src > end)
        {
            uint8_t flags = out[--src];
            for (int i = 0; i < 8 && src > end; i++, flags <<= 1)
            {
                if (flags & 0x80)
                {
                    src -= 2;
                    const uint32_t v = out[src] | (out[src + 1] << 8);
                    uint32_t len = (v >> 12) + 3;
                    const uint32_t disp = (v & 0xFFF) + 3;
                    while (len-- && dst > 0) { out[dst - 1] = out[dst - 1 + disp]; dst--; }
                }
                else out[--dst] = out[--src];
            }
        }
        return out;
    }
};

// (a GARC's files: each entry's first sub-file)
inline std::vector<std::vector<uint8_t>> Garc(const std::vector<uint8_t>& b)
{
    std::vector<std::vector<uint8_t>> out;
    if (b.size() < 0x1C || memcmp(b.data(), "CRAG", 4)) return out;
    const uint32_t dataOff = U32(&b[0x10]);
    uint32_t o = U32(&b[4]);
    if (o + 8 > b.size() || memcmp(&b[o], "OTAF", 4)) return out;
    o += U32(&b[o + 4]);
    if (o + 12 > b.size() || memcmp(&b[o], "BTAF", 4)) return out;
    const uint32_t count = U32(&b[o + 8]);
    uint32_t p = o + 12;
    for (uint32_t i = 0; i < count && p + 4 <= b.size(); i++)
    {
        const uint32_t bits = U32(&b[p]); p += 4;
        bool first = true;
        std::vector<uint8_t> f;
        for (int bit = 0; bit < 32; bit++)
            if ((bits >> bit) & 1)
            {
                if (p + 12 > b.size()) return out;
                const uint32_t s = U32(&b[p]), e = U32(&b[p + 4]);
                if (first && e >= s && (uint64_t)dataOff + e <= b.size()) f.assign(b.begin() + dataOff + s, b.begin() + dataOff + e);
                first = false;
                p += 12;
            }
        out.push_back(f);
    }
    return out;
}

struct LevelMove { int move, level; };
struct Data
{
    bool tried = false, ok = false;
    Family family = F_NONE;
    std::vector<std::vector<uint8_t>> personal;   // (a record each: species, then forms)
    std::vector<std::vector<LevelMove>> levelUp; // (by the personal records' numbering)
    std::vector<int> machines;                    // (machine index -> move: TM01.. then the HMs, the personal bits' order)
};

inline Data& Get() { static Data d; return d; }

// (the personal record of a species in a form: forms past the first are counted from the record's +0x1C)
inline int PersonalIndex(const Data& d, int species, int form)
{
    if (species <= 0 || species >= (int)d.personal.size()) return -1;
    const std::vector<uint8_t>& r = d.personal[species];
    if (form <= 0 || r.size() < 0x22) return species;
    const int first = U16(&r[0x1C]), count = r[0x20];
    return first && form < count && first + form - 1 < (int)d.personal.size() ? first + form - 1 : species;
}

inline const Data& Load(const std::string& rom, uint64_t titleId)
{
    Data& d = Get();
    if (d.tried) return d;
    d.tried = true;
    d.family = FamilyOf(titleId);
    if (d.family == F_NONE) return d;
    Image img;
    if (!img.Open(rom)) return d;
    const char* personal = d.family == F_XY ? "a/2/1/8" : d.family == F_ORAS ? "a/1/9/5" : "a/0/1/7";
    const char* levels = d.family == F_XY ? "a/2/1/4" : d.family == F_ORAS ? "a/1/9/1" : "a/0/1/3";
    d.personal = Garc(img.File(personal));
    for (const auto& f : Garc(img.File(levels)))
    {
        std::vector<LevelMove> l;
        for (size_t o = 0; o + 4 <= f.size(); o += 4)
        {
            const int m = U16(&f[o]), lv = U16(&f[o + 2]);
            if (m == 0xFFFF) break;
            l.push_back({ m, lv });
        }
        d.levelUp.push_back(l);
    }
    // (the machines' moves in the code: TM02 to TM06 are the same five moves in all three families)
    const std::vector<uint8_t> code = img.Code();
    const int count = d.family == F_XY ? 105 : d.family == F_ORAS ? 107 : 100;
    for (size_t o = 0; o + 2 * count <= code.size() && d.machines.empty(); o += 2)
        if (U16(&code[o + 2]) == 337 && U16(&code[o + 4]) == 473 && U16(&code[o + 6]) == 347 && U16(&code[o + 8]) == 46 && U16(&code[o + 10]) == 92)
        {
            std::vector<int> raw;
            bool good = true;
            for (int i = 0; i < count; i++) { const int m = U16(&code[o + 2 * i]); good = good && m >= 1 && m <= 1000; raw.push_back(m); }
            if (!good) continue;
            // (the code lists them in the items' order; the personal records' bits go every TM, then the HMs)
            auto part = [&](int a, int b) { return std::vector<int>(raw.begin() + a, raw.begin() + b); };
            std::vector<int> m;
            auto add = [&](const std::vector<int>& v) { m.insert(m.end(), v.begin(), v.end()); };
            if (d.family == F_XY) { add(part(0, 92)); add(part(97, 105)); add(part(92, 97)); }
            else if (d.family == F_ORAS) { add(part(0, 92)); add(part(98, 106)); add(part(92, 98)); add(part(106, 107)); }
            else m = raw;
            d.machines = m;
        }
    d.ok = d.personal.size() > 700 && !d.levelUp.empty();
    return d;
}

// (the bag item of machine i, 0 = TM01: TM01-92 328.., TM93-95 618.., TM96-100 690.., the HMs 420.., Omega Ruby /
// Alpha Sapphire's HM07 737); -1 = none
inline int MachineOfItem(int item, Family f)
{
    if (item >= 328 && item < 420) return item - 328;
    if (item >= 618 && item <= 620) return 92 + item - 618;
    if (item >= 690 && item <= 694) return 95 + item - 690;
    if (f != F_SM && item >= 420 && item <= 425) return 100 + item - 420;
    if (f == F_ORAS && item == 737) return 106;
    return -1;
}
inline bool CanLearnMachine(const Data& d, int species, int form, int machine)
{
    const int i = PersonalIndex(d, species, form);
    if (i < 0 || machine < 0) return false;
    const std::vector<uint8_t>& r = d.personal[i];
    return r.size() >= 0x28 + 16 && ((r[0x28 + machine / 8] >> (machine % 8)) & 1);
}
// (the HMs' moves, which a Pokemon can't forget for a new one: none in Sun / Moon)
inline bool IsHm(Family f, int move)
{
    if (f == F_SM) return false;
    if (move == 15 || move == 19 || move == 57 || move == 70 || move == 127) return true;
    return f == F_ORAS && (move == 249 || move == 291);
}
} // namespace Cart3ds
