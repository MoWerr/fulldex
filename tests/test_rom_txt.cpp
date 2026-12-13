// game/rom.txt, the note of where the 3DS dump is (rom_txt.h): the path's own UTF-8 bytes and a line end,
// whatever the accents in it (NFC é, NFD e + combining accent, letters of other alphabets).
#include "../frontend/rom_txt.h"
#include <cassert>
#include <iostream>
#include <iterator>

namespace fs = std::filesystem;

static std::string Slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }

int main(int argc, char** argv)
{
    assert(argc == 2);
    const fs::path root = fs::absolute(fs::u8path(argv[1]));
    int failed = 0;
    const char* names[] = {
        "D:\\ROMs\\Pokemon Omega Rubin (Germany).3ds",
        "D:\\ROMs\\Pok\xC3\xA9mon Omega Rubin (Germany).3ds",   // NFC
        "D:\\ROMs\\Poke\xCC\x81mon Omega Rubin (Germany).3ds",  // NFD
        "D:\\Spiele\\Pok\xC3\xA9mon \xC3\x9C" "bersicht\\Omega \xE3\x82\xAA.3ds",
    };
    int n = 0;
    for (const char* name : names)
    {
        const fs::path file = root / ("g" + std::to_string(n++)) / "game" / "rom.txt";
        const bool wrote = RomTxt::Write(file, name);
        const std::string got = Slurp(file);
        const std::string want = std::string(name) + "\r\n";
        const bool ok = wrote && got == want;
        std::cerr << (ok ? "ok   " : "FAIL ") << "rom.txt holds the path's UTF-8 bytes: " << name << "\n";
        if (!ok) failed++;
    }
    // (Written again over an older, longer note: nothing of the old one is left.)
    {
        const fs::path file = root / "again" / "rom.txt";
        RomTxt::Write(file, "D:\\a much longer older path\\Pok\xC3\xA9mon.3ds");
        RomTxt::Write(file, "D:\\b.3ds");
        const bool ok = Slurp(file) == "D:\\b.3ds\r\n";
        std::cerr << (ok ? "ok   " : "FAIL ") << "an older note is replaced\n";
        if (!ok) failed++;
    }
    return failed ? 1 : 0;
}
