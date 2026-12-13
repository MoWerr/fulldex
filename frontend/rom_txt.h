#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

// The note that tells the 3DS game's program where the player's dump is (game/rom.txt, one line). Put On My
// Switch used to make it in its batch file with "echo %FD_GAME%", which cmd.exe writes in the console's own
// code page: a dump with an accent in its name ("Pokémon Omega Rubin") came out as a byte the program does not
// read as UTF-8, so the dump was not found until it was renamed (Discord, Ace). FullDex writes it itself, the
// path's own UTF-8 bytes, then a line end as echo made.
namespace RomTxt
{
inline std::string Contents(const std::string& utf8Rom) { return utf8Rom + "\r\n"; }
inline bool Write(const std::filesystem::path& file, const std::string& utf8Rom)
{
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    const std::string text = Contents(utf8Rom);
    f.write(text.data(), (std::streamsize)text.size());
    return f.good();
}
}
