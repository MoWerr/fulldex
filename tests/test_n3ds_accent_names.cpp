// A 3DS dump whose file name has an accent (a German Omega Ruby is often named "Pokémon Omega Rubin"; the European dump is the one for every language):
// listed like any other, whether the accent is one character (NFC, U+00E9) or an e and a combining
// accent (NFD, U+0065 U+0301), in the ROM folder and in a folder that has one in its name too (Discord,
// Ace). Synthetic dumps only: no real ROM, kit or user data is used.
#include "n3ds.h"
#include "rom_library.h"
#include <cassert>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

static void Put64(std::string& d, size_t at, uint64_t v) { for (int i = 0; i < 8; i++) d[at + i] = (char)(v >> (8 * i)); }
static void Put32(std::string& d, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) d[at + i] = (char)(v >> (8 * i)); }

// (A decrypted .3ds: NCSD, the first partition's NCCH marked decrypted, the product code and title id.)
static std::string MakeDump(uint64_t id, const char* product)
{
    const size_t kNcch = 0x4000;
    std::string d(kNcch + 0x2000, '\0');
    memcpy(&d[0x100], "NCSD", 4);
    Put64(d, 0x108, id);
    Put32(d, 0x120, (uint32_t)(kNcch / 0x200));
    Put32(d, 0x124, (uint32_t)((d.size() - kNcch) / 0x200));
    memcpy(&d[kNcch + 0x100], "NCCH", 4);
    Put64(d, kNcch + 0x108, id);
    Put64(d, kNcch + 0x118, id);
    memcpy(&d[kNcch + 0x150], product, strlen(product));
    d[kNcch + 0x18F] = 4;
    return d;
}
static void Write(const fs::path& p, const std::string& d)
{
    std::ofstream f(p, std::ios::binary);
    f.write(d.data(), (std::streamsize)d.size());
    assert(f.good());
}

static int g_failed = 0;
static void Expect(bool ok, const std::string& what)
{
    std::cerr << (ok ? "ok   " : "FAIL ") << what << "\n";
    if (!ok) g_failed++;
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    const fs::path root = fs::absolute(fs::u8path(argv[1]));
    // (The games' program beside the test's own binary (its folder is the one given), as beside FullDex's: its being there is what lists a dump.)
#ifdef _WIN32
    const fs::path program = root / "3ds/program/Pokemon ORAS.exe"; // (a stand-in file in the test's own folder, never run)
#else
    const fs::path program = root / "3ds/program/pokemon-oras";
#endif
    fs::create_directories(program.parent_path());
    std::ofstream(program) << "#!/bin/sh\n";
    const uint64_t kOr = 0x000400000011C400ull;
    const std::string dump = MakeDump(kOr, "CTR-P-ECRA");
    const char* e = "\xC3\xA9";        // é, one character
    const char* nfd = "e\xCC\x81";     // e and a combining acute accent
    struct Case { const char* label; std::string folder, file; };
    const std::vector<Case> cases = {
        { "plain ASCII name", "ascii", "Pokemon Omega Rubin (Germany).3ds" },
        { "NFC file name", "nfc", std::string("Pok") + e + "mon Omega Rubin (Germany).3ds" },
        { "NFD file name", "nfd", std::string("Pok") + nfd + "mon Omega Rubin (Germany).3ds" },
        { "NFC file name, upper case ext", "nfcup", std::string("Pok") + e + "mon Omega Rubin (Germany).3DS" },
        { "accent in the folder name only", std::string("Pok") + e + "mon ROMs", "Omega Rubin.3ds" },
        { "NFD folder, NFC file", std::string("Pok") + nfd + "mon ROMs nfd", std::string("Pok") + e + "mon Omega Rubin.3ds" },
        { "accent beside non-Latin letters", "mixed", std::string("Pok") + e + "mon \xE3\x82\xAA\xE3\x83\xA1\xE3\x82\xAC Omega.3ds" },
    };
    // (Each case twice: the dump straight in the ROM folder, and in a folder inside it, which the library's walk
    // finds by the file's name alone.)
    for (const bool nested : { false, true })
    for (const Case& c : cases)
    {
        const fs::path top = root / fs::u8path(std::string(nested ? "n-" : "") + c.folder);
        const fs::path dir = nested ? top / "inner" : top;
        fs::create_directories(dir);
        Write(dir / fs::u8path(c.file), dump);
        // (The folders the list walks: found first by RomLibrary, as the launcher does.)
        const std::vector<std::string> dirs = RomLibrary::Folders(top.u8string());
        std::vector<Launcher::Game> games;
        N3ds::AddPc(dirs, root.u8string(), games);
        const std::string label = std::string(c.label) + (nested ? " (in a folder inside)" : "");
        bool found = games.size() == 1 && games[0].code == "ECRA";
        Expect(found, label + ": Omega Ruby listed");
        if (found) Expect(fs::equivalent(fs::u8path(games[0].rom), dir / fs::u8path(c.file)), label + ": its path opens");
        // (And Check, which the launcher also calls with a path it was given.)
        std::string p = (dir / fs::u8path(c.file)).u8string();
        const N3ds::Title* t = N3ds::Check(p, false);
        Expect(t && std::string(t->code) == "ECRA", label + ": Check");
    }
    return g_failed ? 1 : 0;
}
