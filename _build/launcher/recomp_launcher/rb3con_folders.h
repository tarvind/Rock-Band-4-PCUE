// A PlayStation 4 game's Rock Band 3 packages (CON files), played where they are: RB4.exe reads the folders the player
// chose each time it starts (its rb3con.cpp), so there is nothing to convert or keep in step. The launcher only keeps the
// folders and shows what is in them, as ForgeTool finds it ("rb3con-list"; the game's own reading is "rb3con-serve", by the
// same code: Rb3conServer.cs).

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

// The player's folders: rb4_rb3con.txt next to the launcher, a folder a line, UTF-8. RB4.exe reads the same file.
std::vector<std::filesystem::path> Rb3conFolders(const std::filesystem::path& exe_dir);
void SaveRb3conFolders(const std::filesystem::path& exe_dir, const std::vector<std::filesystem::path>& folders);

// What the list says of a song, of a package, and of all of them.
struct Rb3conSong {
  std::string title, artist;  // UTF-8
  std::string skipped;        // why the game does not get it; empty when it does
};
struct Rb3conPack {
  std::string path;    // UTF-8
  std::string shown;   // its path in its folder
  std::string failed;  // why it cannot be read
  bool is_new = false;  // not there when the launcher last closed
  std::vector<Rb3conSong> songs;
};
struct Rb3conList {
  std::vector<Rb3conPack> packs;
  int gone = 0;  // packages there when the launcher last closed, and no longer
  std::string error;  // the folders could not be read at all
};
// Reads the folders and waits for it: a thread's work. Only the packages that are new or changed since the last time are opened (ForgeTool
// keeps what it read next to the list, for the game's own start too); "anew" opens every one, a few seconds for thousands
// of songs, more from a slow disk.
Rb3conList ReadRb3cons(const std::filesystem::path& exe_dir, bool anew);

}  // namespace launcher
