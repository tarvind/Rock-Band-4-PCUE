// A PlayStation 4 game's DLC tab, its section of Rock Band 3 packages (rb3con_folders.h): the folders the game plays them
// from, and what is in them. GXNova's board, as the sections beside it (page_convert.cpp): on the left the folders and under
// them the packages found, each opening to its songs; on the right a panel for the package chosen, or how it works.
//
// The folders are read by ForgeTool on a thread (ReadRb3cons), when the launcher opens, when a folder comes or goes, and with
// Check now. Until it is done the page shows what was found before.

#include <SDL3/SDL_dialog.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <vector>

#include "app.h"
#include "game.h"
#include "launcher_log.h"
#include "pages.h"
#include "rb3con_folders.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

std::string Utf8Of(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

// "1 song", "2 songs".
std::string Counted(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

// The board's measures and its types of text: the ones of the sections beside it.
constexpr float kTop = 150.0f, kBottom = 90.0f, kLeft = 402.0f, kPanelWidth = 550.0f, kMargin = 72.0f, kGap = 40.0f;
constexpr Type kTitle{Font::kTitle, 44, -0.02f};
constexpr Type kIntro{Font::kUiRegular, 20};
constexpr Type kCaps{Font::kMono, 13, 0.16f};
constexpr Type kPath{Font::kMonoBold, 17};
constexpr Type kSub{Font::kUiRegular, 16};
constexpr Type kRow{Font::kUiSemiBold, 18};
constexpr Type kSongName{Font::kUiRegular, 17};
constexpr ImU32 kRowText = Hex(0xE9E1DC);

}  // namespace

// Add folder: Windows' own dialog.
void App::BrowseRb3con() {
  // As BrowseDlc: the dialog answers on a thread of its own, PollRb3con takes the folder.
  auto* holder = new std::shared_ptr<DialogResult>(rb3con_dialog_);
  SDL_ShowOpenFolderDialog(
      [](void* userdata, const char* const* folders, int) {
        auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
        if (folders && folders[0]) {
          std::lock_guard lock((*result)->mutex);
          (*result)->path = folders[0];
        }
        delete result;
      },
      holder, window_, nullptr, false);
}

// Begins a reading, or has another one follow the one that is going on.
void App::ReadRb3conFolders(bool anew) {
  if (rb3con_reading_.valid()) {
    rb3con_again_ = true;  // a folder changed while they are read
    return;
  }
  rb3con_reading_ = std::async(std::launch::async, [dir = exe_dir_, anew] { return ReadRb3cons(dir, anew); });
}

// Once a frame, whatever page is open: begins the first reading, takes a folder that was chosen and a reading that is done.
void App::PollRb3con() {
#ifdef GAME_PS4_TITLE_ID
  if (!rb3con_started_) {
    rb3con_started_ = true;
    rb3con_folders_ = Rb3conFolders(exe_dir_);
    if (!rb3con_folders_.empty()) ReadRb3conFolders();
  }
  std::optional<std::string> chosen;
  {
    std::lock_guard lock(rb3con_dialog_->mutex);
    chosen.swap(rb3con_dialog_->path);
  }
  if (chosen) {
    const std::filesystem::path folder(std::u8string(chosen->begin(), chosen->end()));
    if (std::find(rb3con_folders_.begin(), rb3con_folders_.end(), folder) == rb3con_folders_.end()) {
      rb3con_folders_.push_back(folder);
      SaveRb3conFolders(exe_dir_, rb3con_folders_);
      Log("rb3con: folder added: %s", chosen->c_str());
      ReadRb3conFolders();
    }
  }
  if (rb3con_reading_.valid() && rb3con_reading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    rb3con_list_ = rb3con_reading_.get();
    if (rb3con_again_) {
      rb3con_again_ = false;
      ReadRb3conFolders();
    }
  }
#endif
}

// The page.
void App::Rb3conBoard(const ImRect& window) {
  ImGuiContext& g = *GImGui;
  const float top = window.Min.y + Px(kTop);
  const float bottom = window.Max.y - Px(kBottom);
  const float left = window.Min.x + Px(kLeft);
  const ImRect panel(ImVec2(window.Max.x - Px(kMargin + kPanelWidth), top), ImVec2(window.Max.x - Px(kMargin), bottom));
  const float right = panel.Min.x - Px(kGap);
  const bool reading = rb3con_reading_.valid();
  // What the panel is about: "p12" a package, "d0" a folder's bin, "f" the buttons. What the pointer is on, or the focus.
  std::string& chosen = ps4_board_chosen_;
  ImGuiID chosen_id = 0;
  auto choose = [&](const std::string& key, bool hovered, ImGuiID id) {
    if ((g.NavId == id && g.NavCursorVisible) || hovered) chosen = key;
    if (chosen == key) chosen_id = id;
  };

  // --- The title and its line ---
  DrawLabel(kTitle, ImVec2(left, top), col::kText, t_.rb3con_title, Px(44.0f * 1.1f));
  float y = top + Px(44.0f * 1.1f + 8.0f);
  y += DrawParagraph(kIntro, ImVec2(left, y), right - left, 1.4f, ink::kWarmQuiet, t_.rb3con_intro);
  y += Px(22.0f);

  // --- The folders, each with its bin, and Add folder… and Check now at their right ---
  std::vector<std::array<ImGuiID, 2>> nav;  // a line of the page each, for up and down (its left and right end)
  {
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.height = 44.0f;
    spec.font = 17.0f;
    spec.pad = 20.0f;
    spec.icon = Icon::kPlus;
    const float add_w = PillWidth(spec, t_.convert_add_folder);
    const float cy = y + Px(22.0f);
    LabelMid(kCaps, left + Px(6.0f), cy, ink::kWarmNote, Upper(t_.rb3con_folders));
    const ItemState add = PillButton("##rb3con_add", ImVec2(right - add_w, y), spec, t_.convert_add_folder);
    const ImGuiID add_id = ImGui::GetItemID();
    if (add.pressed) BrowseRb3con();
    choose("f", add.hovered, add_id);
    page_focus_ = add_id;
    ImGuiID first_id = add_id;
    if (!rb3con_folders_.empty()) {
      spec.icon = Icon::kReset;
      const float check_w = PillWidth(spec, t_.rb3con_check);
      const ItemState check = PillButton("##rb3con_check", ImVec2(right - add_w - Px(12.0f) - check_w, y), spec, t_.rb3con_check, !reading);
      if (check.pressed) ReadRb3conFolders(true);
      if (!reading) first_id = ImGui::GetItemID();
      choose("f", check.hovered, first_id);
    }
    nav.push_back({first_id, add_id});
    y += Px(44.0f + 12.0f);
  }
  size_t dropped = SIZE_MAX;  // the folder whose bin was pressed: taken out at the end, as the list is drawn from until then
  for (size_t i = 0; i < rb3con_folders_.size(); ++i) {
    const ImRect r(ImVec2(left, y), ImVec2(right, y + Px(52.0f)));
    ImGui::PushID(int(i));
    FillRect(r, Hex(0xFFFFFF, 9), 14.0f);
    StrokeRect(r, Hex(0xFFFFFF, 22), 14.0f);
    DrawIcon(Icon::kFolder, ImVec2(r.Min.x + Px(18.0f), r.GetCenter().y - Px(11.0f)), 22.0f, col::kAccent, 1.9f);
    const ImRect bin(ImVec2(r.Max.x - Px(48.0f), r.GetCenter().y - Px(18.0f)), ImVec2(r.Max.x - Px(12.0f), r.GetCenter().y + Px(18.0f)));
    const ItemState state = Item("##drop", bin);
    const ImGuiID id = ImGui::GetItemID();
    nav.push_back({id, id});
    choose("d" + std::to_string(i), state.hovered, id);
    if (state.hovered || state.focused) FillRect(bin, Fade(ink::kRed, 0.16f), 10.0f);
    if (state.focused) StrokeRect(bin, col::kAccent, 10.0f, 2.0f);
    DrawIcon(Icon::kTrash, ImVec2(bin.GetCenter().x - Px(9.0f), bin.GetCenter().y - Px(9.0f)), 18.0f,
             state.hovered || state.focused ? ink::kRed : ink::kWarmQuiet, 2.0f);
    if (state.pressed) dropped = i;
    LabelMid(kPath, r.Min.x + Px(56.0f), r.GetCenter().y, col::kText,
             Ellipsize(kPath, Utf8Of(rb3con_folders_[i]), bin.Min.x - Px(12.0f) - r.Min.x - Px(56.0f)));
    ImGui::PopID();
    y = r.Max.y + Px(6.0f);
  }

  // --- The packages: how many, then each, with its songs under it when it is open ---
  y += Px(20.0f);
  int songs = 0, left_out = 0;
  for (const Rb3conPack& pack : rb3con_list_.packs) {
    left_out += pack.songs.empty();
    for (const Rb3conSong& song : pack.songs) (song.skipped.empty() ? songs : left_out) += 1;
  }
  {
    const float cy = y + LineHeight(kCaps) * 0.5f;
    LabelMid(kCaps, left + Px(6.0f), cy, ink::kWarmNote, Upper(t_.rb3con_found));
    std::string count = reading ? std::string(t_.rb3con_reading)
                                : Counted(int(rb3con_list_.packs.size()), "pack", "packs") + " \xC2\xB7 " + Counted(songs, "song", "songs");
    LabelMid(kSub, right - Px(6.0f) - MeasureText(kSub, count).x, cy, ink::kWarmQuiet, count);
    y += LineHeight(kCaps) + Px(14.0f);
  }
  const ImRect area(ImVec2(left, y), ImVec2(right + Px(16.0f), bottom));
  if (rb3con_list_.packs.empty()) {
    const bool error = !rb3con_list_.error.empty() && !reading;
    const std::string text = error ? rb3con_list_.error
                             : reading ? std::string(t_.rb3con_reading)
                             : rb3con_folders_.empty() ? std::string(t_.rb3con_no_folder) : std::string(t_.rb3con_empty);
    const float w = right - left - Px(80.0f);
    DrawParagraph(kSub, ImVec2(left + Px(40.0f), area.GetCenter().y - Px(20.0f)), w, 1.4f, error ? ink::kRed : ink::kWarmOff, text);
  } else {
    BeginScroll("##rb3con_packs", area);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float row_left = origin.x + Px(2.0f), row_right = origin.x + (right - left) - Px(2.0f);
    float ry = origin.y + Px(2.0f);
    for (size_t i = 0; i < rb3con_list_.packs.size(); ++i) {
      const Rb3conPack& pack = rb3con_list_.packs[i];
      const bool open = rb3con_open_.count(pack.path) != 0;
      const ImRect r(ImVec2(row_left, ry), ImVec2(row_right, ry + Px(60.0f)));
      ImGui::PushID(int(i));
      const ItemState state = Item("##pack", r);
      const ImGuiID id = ImGui::GetItemID();
      ImGui::PopID();
      nav.push_back({id, id});
      const std::string key = "p" + std::to_string(i);
      choose(key, state.hovered, id);
      const bool on = chosen == key;
      if (state.focused) {
        FillRect(r, Fade(col::kAccent, 0.12f), 14.0f);
        StrokeRect(r, col::kAccent, 14.0f, 2.0f);
      } else {
        FillRect(r, Hex(0xFFFFFF, on ? 16 : 8), 14.0f);
      }
      if (state.pressed) {
        if (open) rb3con_open_.erase(pack.path); else rb3con_open_.insert(pack.path);
      }
      DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight, ImVec2(r.Min.x + Px(16.0f), r.GetCenter().y - Px(10.0f)), 20.0f,
               ink::kWarmQuiet, 2.0f);
      const int skipped = int(std::count_if(pack.songs.begin(), pack.songs.end(), [](const Rb3conSong& s) { return !s.skipped.empty(); }));
      std::string line = pack.failed.empty() ? Counted(int(pack.songs.size()), "song", "songs") : pack.failed;
      if (skipped) line += " \xC2\xB7 " + std::to_string(skipped) + " " + t_.rb3con_not_played;
      float text_right = r.Max.x - Px(20.0f);
      if (pack.is_new) {
        const std::string tag = Upper(t_.rb3con_new);
        text_right -= MeasureText(kCaps, tag).x;
        LabelMid(kCaps, text_right, r.GetCenter().y, col::kAccent, tag);
        text_right -= Px(14.0f);
      }
      const float tx = r.Min.x + Px(52.0f), tw = text_right - tx;
      LabelMid(kRow, tx, r.GetCenter().y - Px(11.0f), on ? col::kText : kRowText, Ellipsize(kRow, pack.shown, tw));
      LabelMid(kSub, tx, r.GetCenter().y + Px(12.0f), !pack.failed.empty() ? ink::kRed : skipped ? ink::kYellow : ink::kWarmQuiet,
               Ellipsize(kSub, line, tw));
      ry = r.Max.y + Px(6.0f);
      if (!open) continue;
      for (const Rb3conSong& song : pack.songs) {
        const float cy = ry + Px(15.0f);
        std::string text = song.artist.empty() ? song.title : song.title + " \xC2\xB7 " + song.artist;
        if (!song.skipped.empty()) text += " (" + song.skipped + ")";
        LabelMid(kSongName, tx, cy, song.skipped.empty() ? kRowText : ink::kYellow, Ellipsize(kSongName, text, r.Max.x - Px(20.0f) - tx));
        ry += Px(30.0f);
      }
      ry += Px(10.0f);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(row_right - origin.x, ry - origin.y + Px(40.0f)));
    FadeScrollEnd(window, area);
    EndScroll();
  }
  ColumnNav(nav);
  if (chosen_id) page_focus_ = chosen_id;
  if (!chosen_id) chosen = "f";

  // --- The panel: the chosen package, or how it works ---
  DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)), ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
  float py = inner.Min.y;
  const size_t at = chosen.size() > 1 && chosen[0] == 'p' ? size_t(std::stoul(chosen.substr(1))) : SIZE_MAX;
  if (at < rb3con_list_.packs.size()) {
    const Rb3conPack& pack = rb3con_list_.packs[at];
    py = PanelHeading(inner, py, t_.rb3con_title, pack.shown, pack.failed.empty() ? t_.rb3con_pack_text : t_.rb3con_pack_failed);
    py += PanelFact(inner, py, t_.gx_dlc_file, pack.path, true);
    py += PanelFact(inner, py, t_.rb3con_songs, std::to_string(pack.songs.size()));
    if (!pack.failed.empty()) {
      PanelNote(inner, py + Px(18.0f), Icon::kAlert, ink::kRed, Fade(ink::kRed, 0.1f), kRowText, pack.failed);
    }
  } else {
    py = PanelHeading(inner, py, t_.rb3con_title, t_.rb3con_heading, t_.rb3con_text);
    py += PanelFact(inner, py, t_.rb3con_songs, std::to_string(songs));
    if (left_out) py += PanelFact(inner, py, t_.rb3con_left_out, std::to_string(left_out));
    if (rb3con_list_.gone) py += PanelFact(inner, py, t_.rb3con_gone, std::to_string(rb3con_list_.gone));
    PanelNote(inner, py + Px(18.0f), Icon::kInfo, col::kAccent, Fade(col::kAccent, 0.1f), kRowText, t_.rb3con_when);
  }

  // Only the folder's line goes; nothing in it is touched.
  if (dropped < rb3con_folders_.size()) {
    Log("rb3con: folder taken out: %s", Utf8Of(rb3con_folders_[dropped]).c_str());
    rb3con_folders_.erase(rb3con_folders_.begin() + ptrdiff_t(dropped));
    SaveRb3conFolders(exe_dir_, rb3con_folders_);
    ReadRb3conFolders();
  }
}

}  // namespace launcher
