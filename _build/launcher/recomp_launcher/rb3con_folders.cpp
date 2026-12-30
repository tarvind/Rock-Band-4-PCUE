// The Rock Band 3 packages of the player's folders: see rb3con_folders.h.

#include "rb3con_folders.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <mutex>
#include <optional>
#include <set>

#include "convert.h"
#include "dlc.h"
#include "launcher_log.h"

namespace launcher {
namespace {

namespace fs = std::filesystem;

// Paths are UTF-8 in the files and in what the launcher shows, whatever Windows' own code page is.
std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

fs::path PathOfUtf8(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

fs::path FoldersFile(const fs::path& exe_dir) { return exe_dir / "rb4_rb3con.txt"; }

// ForgeTool's list (Rb3conServer.cs, List): "P<TAB>path<TAB>name shown<TAB>why not" a package, and after it
// "S<TAB>title<TAB>artist<TAB>why not" each of its songs. The last field is empty when all is well. A line of any other kind is
// passed over.
std::vector<Rb3conPack> Parse(const fs::path& file) {
  std::vector<Rb3conPack> packs;
  std::ifstream in(file, std::ios::binary);
  for (std::string line; std::getline(in, line);) {
    std::vector<std::string> fields;
    for (size_t at = 0;;) {
      const size_t tab = line.find('\t', at);
      fields.push_back(line.substr(at, tab == std::string::npos ? tab : tab - at));
      if (tab == std::string::npos) break;
      at = tab + 1;
    }
    if (fields.size() != 4) continue;
    if (fields[0] == "P") {
      packs.push_back({fields[1], fields[2], fields[3]});
    } else if (fields[0] == "S" && !packs.empty()) {
      packs.back().songs.push_back({fields[1], fields[2], fields[3]});
    }
  }
  return packs;
}

}  // namespace

// Lines that begin with # are remarks.
std::vector<fs::path> Rb3conFolders(const fs::path& exe_dir) {
  std::vector<fs::path> folders;
  std::ifstream in(FoldersFile(exe_dir), std::ios::binary);
  for (std::string line; std::getline(in, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (!line.empty() && line.front() != '#') folders.push_back(PathOfUtf8(line));
  }
  return folders;
}

void SaveRb3conFolders(const fs::path& exe_dir, const std::vector<fs::path>& folders) {
  std::ofstream out(FoldersFile(exe_dir), std::ios::binary | std::ios::trunc);
  out << "# Folders of Rock Band 3 packages (rb3con) the game plays where they are, one a line (the DLC tab writes them).\n";
  for (const fs::path& folder : folders) out << Utf8(folder) << '\n';
}

Rb3conList ReadRb3cons(const fs::path& exe_dir, bool anew) {
  const auto start = std::chrono::steady_clock::now();
  Rb3conList list;
  const fs::path work = GameUserDataFolder(exe_dir) / "rb3con";
  const fs::path file = work / "list.txt", log = work / "list.log";
  // What was there when the launcher last closed: the list it left, read before the first one of this run replaces it. What
  // is not in it is marked new, for as long as this run lasts.
  static std::mutex mutex;
  static std::optional<std::set<std::string>> before;
  std::lock_guard lock(mutex);
  std::error_code ec;
  if (!before) {
    before.emplace();
    for (const Rb3conPack& pack : Parse(file)) before->insert(pack.path);
  }
  if (Rb3conFolders(exe_dir).empty()) {
    fs::remove(file, ec);
    return list;
  }
  // The old list goes first: one that is there afterwards is this reading's.
  fs::create_directories(work, ec);
  fs::remove(file, ec);
  fs::remove(log, ec);
  const fs::path tool = OnyxProgram(exe_dir);
  if (tool.empty()) {
    list.error = "ForgeTool is missing: it belongs in the forgetool folder next to the launcher.";
    return list;
  }
  static const std::atomic<bool> never{false};  // it is not stopped: it only reads, for seconds
  std::vector<std::string> args{"rb3con-list", "@0", "@1"};
  if (anew) args.push_back("anew");
  const int code = RunTool(tool, {FoldersFile(exe_dir), file}, args, log, never, list.error);
  if (code != 0 || !fs::is_regular_file(file, ec)) {
    if (list.error.empty()) list.error = "The folders could not be read (see user\\rb3con\\list.log).";
    Log("rb3con: ForgeTool failed (%d): %s", code, list.error.c_str());
    return list;
  }
  list.error.clear();
  list.packs = Parse(file);
  std::set<std::string> now;
  size_t songs = 0;
  for (Rb3conPack& pack : list.packs) {
    // (With no list from before, everything would be new: then nothing is marked.)
    pack.is_new = !before->empty() && !before->count(pack.path);
    now.insert(pack.path);
    songs += pack.songs.size();
  }
  for (const std::string& path : *before) list.gone += !now.count(path);
  Log("rb3con: %d packages with %d songs, %d gone since the last time, in %.1f s%s", int(list.packs.size()), int(songs), list.gone,
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), anew ? " (every one read anew)" : "");
  return list;
}

}  // namespace launcher
