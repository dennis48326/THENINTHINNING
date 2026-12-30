// The start-up launcher (see launcher.h): a broadcast-style front end drawn with Dear ImGui (SDL3 + the
// renderer's Direct3D 11 device, gfx_d3d11.c) in the game window, before the game loads. Pages: GAME (the game
// files, sound), DISPLAY (window, aspect ratio), GRAPHICS (resolution, antialiasing, filtering), MUSIC (the songs
// folder), CONTROLS (the keyboard map, pads found). PLAY BALL starts the game; settings live in TheNinthInning.ini.
#include "launcher.h"

extern "C" {
#include "gfx_d3d11.h"
#include "keyboard.h"
}

#include <windows.h>
#include <shellapi.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_dialog.h>
#include <d3d11.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

// ---- Look: red, white type on charcoal, a ball field below ------------------------------------------
ImVec4 Rgb(int r, int g, int b, float a = 1.0f) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a); }
ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }
const ImVec4 kBg = Rgb(0x0b, 0x0c, 0x10);
const ImVec4 kPanel = Rgb(0x15, 0x17, 0x1d, 0.94f);
const ImVec4 kPanelHi = Rgb(0x22, 0x25, 0x2e);
const ImVec4 kRed = Rgb(0xcc, 0x10, 0x1a);
const ImVec4 kRedHi = Rgb(0xe8, 0x24, 0x2e);
const ImVec4 kRedDark = Rgb(0x7a, 0x08, 0x10);
const ImVec4 kWhite = Rgb(0xf4, 0xf4, 0xf6);
const ImVec4 kGrey = Rgb(0x9a, 0x9e, 0xa8);
const ImVec4 kGreyDim = Rgb(0x5a, 0x5e, 0x68);
const ImVec4 kGold = Rgb(0xf2, 0xc2, 0x1b);
const ImVec4 kGrass = Rgb(0x3c, 0x8a, 0x34);
const ImVec4 kGrassFar = Rgb(0x1e, 0x55, 0x22);
const ImVec4 kOk = Rgb(0x5c, 0xd6, 0x6b);

const float kBodySizes[] = {14, 17, 20, 24, 29, 35, 42};
const float kTitleSizes[] = {30, 40, 52, 66, 84, 106};
ImFont* g_body[7] = {};
ImFont* g_bold[7] = {};
ImFont* g_title[6] = {};
float g_s = 1.0f;  // layout scale: window height / 720

template <std::size_t N>
ImFont* pick(ImFont* (&fonts)[N], const float (&sizes)[N], float want) {
  std::size_t best = 0;
  for (std::size_t i = 0; i < N; ++i)
    if (std::fabs(sizes[i] - want) < std::fabs(sizes[best] - want)) best = i;
  return fonts[best] ? fonts[best] : ImGui::GetIO().Fonts->Fonts[0];
}

std::string exe_dir() {  // with a trailing separator
  char p[MAX_PATH] = "";
  GetModuleFileNameA(nullptr, p, MAX_PATH);
  std::string s = p;
  return s.substr(0, s.find_last_of('\\') + 1);
}
std::string ini_path() { return exe_dir() + "TheNinthInning.ini"; }

// Paths: the ANSI code page in the settings, UTF-8 for ImGui and SDL.
std::string convert_cp(const std::string& s, UINT from, UINT to) {
  if (s.empty()) return s;
  std::wstring w(s.size() + 1, 0);
  w.resize(std::size_t(MultiByteToWideChar(from, 0, s.c_str(), int(s.size()), &w[0], int(w.size()))));
  std::string o(w.size() * 4 + 1, 0);
  o.resize(std::size_t(WideCharToMultiByte(to, 0, w.c_str(), int(w.size()), &o[0], int(o.size()), nullptr, nullptr)));
  return o;
}
std::string to_utf8(const std::string& s) { return convert_cp(s, CP_ACP, CP_UTF8); }
std::string to_ansi(const std::string& s) { return convert_cp(s, CP_UTF8, CP_ACP); }

std::string full_path(const std::string& p) {
  char b[1200];
  const DWORD n = GetFullPathNameA(p.c_str(), sizeof b, b, nullptr);
  std::string s = n && n < sizeof b ? b : p;
  while (s.size() > 3 && s.back() == '\\') s.pop_back();
  return s;
}


double now_s() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

bool file_exists(const std::string& p) { return std::ifstream(p, std::ios::binary).good(); }

// ---- The game files: <dir>\default.xbe and its certificate (header +0x104 base, +0x118 certificate; certificate
// +8 title ID, +0xC the title in UTF-16, +0xA0 regions). --------------------------------------------------------
struct GameCheck {
  std::string dir;
  bool ok = false;
  std::string title, id, region, error;
};

// The build this program was made from: its link time (+0x114) and entry point (+0x128). The code of another one is elsewhere.
const std::uint32_t kXbeTime = 0x4320EB8Au, kXbeEntry = 0xA8FD47DFu;

void check_xbe(GameCheck& c, const unsigned char* head, std::size_t size) {  // default.xbe's first 4 KB
  if (!size) {
    c.error = "There is no default.xbe";
    return;
  }
  if (size < 0x180 || std::memcmp(head, "XBEH", 4)) {
    c.error = "default.xbe is not an Xbox executable";
    return;
  }
  std::uint32_t base = 0, cert = 0, time = 0, entry = 0;
  std::memcpy(&time, &head[0x114], 4);
  std::memcpy(&entry, &head[0x128], 4);
  std::memcpy(&base, &head[0x104], 4);
  std::memcpy(&cert, &head[0x118], 4);
  if (cert > base && cert - base + 0xA4 <= size) {
    const unsigned char* cb = &head[cert - base];
    std::uint32_t tid = 0, regions = 0;
    std::memcpy(&tid, cb + 8, 4);
    std::memcpy(&regions, cb + 0xA0, 4);
    for (int i = 0; i < 40; ++i) {
      const unsigned ch = unsigned(cb[0xC + i * 2] | (cb[0xD + i * 2] << 8));
      if (!ch) break;
      c.title += ch < 128 ? char(ch) : '?';
    }
    char id[16];
    std::snprintf(id, sizeof id, "%c%c-%03u", char(tid >> 24), char((tid >> 16) & 0xFF), unsigned(tid & 0xFFFF));
    c.id = id;
    c.region = (regions & 1 ? std::string("North America, ") : "") + (regions & 2 ? "Japan, " : "") +
               (regions & 4 ? "Europe / Australia, " : "");
    if (c.region.size() > 2) c.region.resize(c.region.size() - 2);
  }
  if (c.title.find("Baseball 2K5") == std::string::npos) {
    c.error = "This is not Major League Baseball 2K5 (" + (c.title.empty() ? std::string("no title") : c.title) + ")";
    return;
  }
  if (time != kXbeTime || entry != kXbeEntry) {
    c.error = "This is another or a changed release of Major League Baseball 2K5" + (c.region.empty() ? "" : " (" + c.region + ")") +
              ". Only the original North American disc works";
    return;
  }
  c.ok = true;
}
void check_game(GameCheck& c, const std::string& dir) {
  c = GameCheck{};
  c.dir = dir;
  std::ifstream f(dir + "\\default.xbe", std::ios::binary);
  std::vector<unsigned char> head(0x1000);
  if (f) f.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
  check_xbe(c, head.data(), f || f.gcount() ? std::size_t(f.gcount()) : 0);
}

#include "disc_image.inc"

// ---- State --------------------------------------------------------------------------------------------
enum Page { PageGame, PageDisplay, PageGraphics, PageMusic, PageControls, PageCount };
const char* const kPageNames[PageCount] = {"GAME", "DISPLAY", "GRAPHICS", "MUSIC", "CONTROLS"};
const char* const kPageBlurbs[PageCount] = {"Game files and sound", "Window and aspect ratio", "Resolution and smoothing",
                                            "Your own songs in the game", "Keyboard and gamepads"};

// A folder setting: its text box, and the folder dialog's answer (which may come on another thread).
struct Folder {
  char* value = nullptr;  // in MlbSettings
  char buf[1024] = {};
  std::mutex mutex;
  std::string picked;
};

struct Launcher {
  MlbSettings* s = nullptr;
  int page = PageGame;
  GameCheck game;
  Folder gameDir, musicDir;
  Folder imagePick, imageDir;  // the disc image dialog's answer, and the folder to unpack into
  char imageTo[1024] = {};
  DiscImage image;
  bool imageShown = false;
  Unpacker unpack;
  std::string musicSeen;       // the folder counted
  double musicAt = -10;        // when
  int songs = 0, soundtracks = 0;
  bool musicExists = false;
  bool kickoff = false, quit = false;
  SDL_Window* window = nullptr;
  std::vector<int> msaaModes;  // sample counts this GPU renders (1 always)
  double t0 = 0;
};

void SDLCALL on_pick(void* user, const char* const* files, int) {
  auto* f = static_cast<Folder*>(user);
  std::lock_guard<std::mutex> lock(f->mutex);
  if (files && files[0]) f->picked = files[0];
}

void folder_init(Folder& f, char* value) {
  f.value = value;
  std::snprintf(f.buf, sizeof f.buf, "%s", to_utf8(value).c_str());
}
void folder_poll(Folder& f) {
  std::lock_guard<std::mutex> lock(f.mutex);
  if (f.picked.empty()) return;
  std::snprintf(f.buf, sizeof f.buf, "%s", f.picked.c_str());
  std::snprintf(f.value, 1024, "%s", to_ansi(f.picked).c_str());
  f.picked.clear();
}

std::string game_dir_of(const MlbSettings* s) {
  char b[1200];
  mlb_game_dir(s, b, sizeof b);
  return b;
}
std::string music_dir_of(const MlbSettings* s) {
  char b[1200];
  mlb_music_dir(s, b, sizeof b);
  return b;
}

// The songs music_import.c will find: loose ones, and those one folder down (a soundtrack each).
int songs_in(const std::string& dir) {
  int n = 0;
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    const char* dot = std::strrchr(fd.cFileName, '.');
    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !dot) continue;
    for (const char* e : {".mp3", ".m4a", ".aac", ".flac", ".wav", ".wma", ".ogg", ".opus"})
      if (!_stricmp(dot, e)) ++n;
  } while (FindNextFileA(h, &fd));
  FindClose(h);
  return n;
}
void count_songs(Launcher& l, double t) {
  const std::string dir = music_dir_of(l.s);
  if (dir == l.musicSeen && t - l.musicAt < 2) return;
  l.musicSeen = dir;
  l.musicAt = t;
  const DWORD a = GetFileAttributesA(dir.c_str());
  l.musicExists = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
  l.songs = songs_in(dir);
  l.soundtracks = l.songs > 0;
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
    if (const int n = songs_in(dir + "\\" + fd.cFileName)) l.songs += n, ++l.soundtracks;
  } while (FindNextFileA(h, &fd));
  FindClose(h);
}

// ---- Style and fonts ------------------------------------------------------------------------------------
void apply_style() {
  ImGuiStyle& st = ImGui::GetStyle();
  st = ImGuiStyle();
  st.WindowRounding = 0; st.ChildRounding = 0; st.FrameRounding = 2; st.GrabRounding = 2; st.PopupRounding = 2;
  st.WindowBorderSize = 0; st.FrameBorderSize = 0; st.ChildBorderSize = 0;
  st.FramePadding = ImVec2(10, 7);
  st.ItemSpacing = ImVec2(10, 9);
  ImVec4* c = st.Colors;
  c[ImGuiCol_Text] = kWhite;
  c[ImGuiCol_TextDisabled] = kGreyDim;
  c[ImGuiCol_WindowBg] = Rgb(0, 0, 0, 0);
  c[ImGuiCol_ChildBg] = Rgb(0, 0, 0, 0);
  c[ImGuiCol_PopupBg] = Rgb(0x1a, 0x1c, 0x23, 0.99f);
  c[ImGuiCol_Border] = Rgb(0x33, 0x36, 0x40);
  c[ImGuiCol_FrameBg] = Rgb(0x23, 0x26, 0x2f);
  c[ImGuiCol_FrameBgHovered] = Rgb(0x30, 0x34, 0x40);
  c[ImGuiCol_FrameBgActive] = Rgb(0x3a, 0x3f, 0x4c);
  c[ImGuiCol_Button] = Rgb(0x2a, 0x2d, 0x37);
  c[ImGuiCol_ButtonHovered] = Rgb(0x3a, 0x3e, 0x4b);
  c[ImGuiCol_ButtonActive] = kRedDark;
  c[ImGuiCol_Header] = kRedDark;
  c[ImGuiCol_HeaderHovered] = kRed;
  c[ImGuiCol_HeaderActive] = kRedHi;
  c[ImGuiCol_CheckMark] = kWhite;
  c[ImGuiCol_SliderGrab] = kRed;
  c[ImGuiCol_SliderGrabActive] = kRedHi;
  c[ImGuiCol_ScrollbarBg] = Rgb(0, 0, 0, 0.2f);
  c[ImGuiCol_ScrollbarGrab] = Rgb(0x3a, 0x3e, 0x4b);
  c[ImGuiCol_Separator] = Rgb(0x33, 0x36, 0x40);
  c[ImGuiCol_NavCursor] = kGold;
  c[ImGuiCol_TableHeaderBg] = Rgb(0x23, 0x26, 0x2f);
  c[ImGuiCol_TableBorderStrong] = Rgb(0x33, 0x36, 0x40);
  c[ImGuiCol_TableBorderLight] = Rgb(0x26, 0x29, 0x32);
  c[ImGuiCol_TableRowBg] = Rgb(0, 0, 0, 0);
  c[ImGuiCol_TableRowBgAlt] = Rgb(0xff, 0xff, 0xff, 0.03f);
}

void load_fonts() {  // Segoe UI (+ Arial Black for the title) from the system when present, else ImGui's own
  ImGuiIO& io = ImGui::GetIO();
  const char* windir = std::getenv("WINDIR");
  const std::string fonts = std::string(windir ? windir : "C:\\Windows") + "\\Fonts\\";
  auto first = [&](std::initializer_list<const char*> names) {
    for (const char* n : names)
      if (file_exists(fonts + n)) return fonts + n;
    return std::string();
  };
  const std::string regular = first({"segoeui.ttf", "arial.ttf"});
  const std::string boldf = first({"segoeuib.ttf", "arialbd.ttf"});
  const std::string black = first({"ariblk.ttf", "seguibl.ttf", "segoeuib.ttf", "arialbd.ttf"});
  io.Fonts->Clear();
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  auto add = [&](const std::string& file, float size) -> ImFont* {
    ImFont* f = file.empty() ? nullptr : io.Fonts->AddFontFromFileTTF(file.c_str(), size, &cfg);
    if (!f) {
      ImFontConfig d;
      d.SizePixels = size;
      f = io.Fonts->AddFontDefault(&d);
    }
    return f;
  };
  for (std::size_t i = 0; i < 7; ++i) {
    g_body[i] = add(regular, kBodySizes[i]);
    g_bold[i] = add(boldf, kBodySizes[i]);
  }
  for (std::size_t i = 0; i < 6; ++i) g_title[i] = add(black, kTitleSizes[i]);
  io.FontDefault = g_body[1];
}

void text_at(ImDrawList* dl, ImFont* f, ImVec2 p, const ImVec4& c, const char* s) { dl->AddText(f, f->FontSize, p, U32(c), s); }

// ---- Backdrop: charcoal, a slow light sweep, and the ball field gliding by under the panels --------------------
void draw_backdrop(ImDrawList* dl, ImVec2 sz, double t) {
  dl->AddRectFilled(ImVec2(0, 0), sz, U32(kBg));
  const float top = sz.y * 0.80f, h = sz.y - top;
  dl->AddRectFilledMultiColor(ImVec2(0, top), sz, U32(kGrassFar), U32(kGrassFar), U32(kGrass), U32(kGrass));
  const float period = 1800 * g_s, lean = 46 * g_s;
  const float off = std::fmod(float(t) * 26.0f * g_s, period);
  auto band = [&](float x, float w, ImU32 c) {
    dl->AddQuadFilled(ImVec2(x, top), ImVec2(x + w * 0.8f, top), ImVec2(x + w - lean, sz.y), ImVec2(x - lean, sz.y), c);
  };
  // the mower's stripes
  for (float x = off - period; x < sz.x + 200 * g_s; x += 150 * g_s) band(x, 75 * g_s, U32(Rgb(0xff, 0xff, 0xff, 0.07f)));
  // repeating: the diamond with its bases and mound, then a foul line and the warning track
  const ImU32 dirt = U32(Rgb(0xa8, 0x6a, 0x3c)), chalk = U32(Rgb(0xf6, 0xf4, 0xee, 0.92f)), grass = U32(Rgb(0x34, 0x7c, 0x2e));
  for (float x = off - period; x < sz.x + period * 0.5f; x += period) {
    const ImVec2 c(x + 560 * g_s, top + h * 0.50f);
    auto diamond = [&](float rx, float ry, ImU32 col) {
      dl->AddQuadFilled(ImVec2(c.x, c.y - ry), ImVec2(c.x + rx, c.y), ImVec2(c.x, c.y + ry), ImVec2(c.x - rx, c.y), col);
    };
    dl->AddEllipseFilled(c, ImVec2(330 * g_s, h * 0.46f), dirt, 0, 64);
    diamond(262 * g_s, h * 0.355f, grass);
    dl->AddQuad(ImVec2(c.x, c.y - h * 0.40f), ImVec2(c.x + 296 * g_s, c.y), ImVec2(c.x, c.y + h * 0.40f), ImVec2(c.x - 296 * g_s, c.y),
                U32(Rgb(0xf6, 0xf4, 0xee, 0.45f)), 2 * g_s);
    dl->AddEllipseFilled(c, ImVec2(34 * g_s, h * 0.075f), dirt, 0, 32);
    dl->AddRectFilled(ImVec2(c.x - 9 * g_s, c.y - 2 * g_s), ImVec2(c.x + 9 * g_s, c.y + 1 * g_s), chalk);
    for (const ImVec2 b : {ImVec2(0, -h * 0.40f), ImVec2(296 * g_s, 0), ImVec2(0, h * 0.40f), ImVec2(-296 * g_s, 0)}) {
      const float w = 13 * g_s, v = 5 * g_s;
      dl->AddQuadFilled(ImVec2(c.x + b.x, c.y + b.y - v), ImVec2(c.x + b.x + w, c.y + b.y), ImVec2(c.x + b.x, c.y + b.y + v),
                        ImVec2(c.x + b.x - w, c.y + b.y), chalk);
    }
    band(x + 1130 * g_s, 8 * g_s, chalk);
    band(x + 1420 * g_s, 120 * g_s, dirt);
  }
  dl->AddRectFilled(ImVec2(0, top - 4 * g_s), ImVec2(sz.x, top), U32(Rgb(0x10, 0x2a, 0x14)));
  // stadium lights sweeping across the top
  const float sx = float(std::fmod(t * 0.07, 1.4) - 0.2) * sz.x;
  for (int i = 0; i < 6; ++i)
    dl->AddCircleFilled(ImVec2(sx, -sz.y * 0.15f), sz.y * (0.25f + 0.08f * i), U32(Rgb(0xff, 0xff, 0xff, 0.012f)), 64);
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(sz.x, 6 * g_s), U32(kRed));
}

// The header: the title in the game's type, a red tag, the version line.
void draw_header(ImDrawList* dl, ImVec2 sz, const Launcher& l) {
  const float x = 48 * g_s, y = 34 * g_s;
  ImFont* tag = pick(g_title, kTitleSizes, 40 * g_s);
  ImFont* title = pick(g_title, kTitleSizes, 66 * g_s);
  // "THE NINTH" on a red slab, then "INNING"
  const ImVec2 tagSz = tag->CalcTextSizeA(tag->FontSize, FLT_MAX, 0, "THE NINTH");
  const float slabH = title->FontSize * 0.86f;
  const ImVec2 a(x, y + (title->FontSize - slabH) * 0.5f);
  const ImVec2 b(a.x + tagSz.x + 34 * g_s, a.y + slabH);
  dl->AddQuadFilled(ImVec2(a.x + 12 * g_s, a.y), ImVec2(b.x, a.y), ImVec2(b.x - 12 * g_s, b.y), ImVec2(a.x, b.y), U32(kRed));
  text_at(dl, tag, ImVec2(a.x + 17 * g_s, a.y + (slabH - tag->FontSize) * 0.5f), kWhite, "THE NINTH");
  text_at(dl, title, ImVec2(b.x + 4 * g_s, y), kWhite, "INNING");
  ImFont* sub = pick(g_bold, kBodySizes, 17 * g_s);
  const ImVec2 tsz = title->CalcTextSizeA(title->FontSize, FLT_MAX, 0, "INNING");
  text_at(dl, sub, ImVec2(b.x + 26 * g_s + tsz.x, y + title->FontSize * 0.30f), kGold, "MLB 2K5 ON PC");
  text_at(dl, sub, ImVec2(b.x + 26 * g_s + tsz.x, y + title->FontSize * 0.30f + sub->FontSize * 1.2f), kGrey,
          "Static recompilation of the Xbox game");
  // the game status pill at the right
  ImFont* f = pick(g_bold, kBodySizes, 17 * g_s);
  const char* st = l.game.ok ? "GAME FILES READY" : "GAME FILES NEEDED";
  const ImVec2 ssz = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0, st);
  const ImVec2 pa(sz.x - 48 * g_s - ssz.x - 40 * g_s, y + 14 * g_s), pb(sz.x - 48 * g_s, pa.y + ssz.y + 16 * g_s);
  dl->AddRectFilled(pa, pb, U32(kPanelHi), 4 * g_s);
  dl->AddCircleFilled(ImVec2(pa.x + 16 * g_s, (pa.y + pb.y) * 0.5f), 5 * g_s, U32(l.game.ok ? kOk : kGold));
  text_at(dl, f, ImVec2(pa.x + 30 * g_s, pa.y + 8 * g_s), kWhite, st);
}

// ---- Widgets -----------------------------------------------------------------------------------------------
void heading(const char* s) {
  ImGui::PushFont(pick(g_bold, kBodySizes, 24 * g_s));
  ImGui::TextColored(kWhite, "%s", s);
  ImGui::PopFont();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y - 4 * g_s), ImVec2(p.x + 46 * g_s, p.y - 1 * g_s), U32(kRed));
  ImGui::Dummy(ImVec2(1, 6 * g_s));
}
void note(const char* s) {
  ImGui::PushStyleColor(ImGuiCol_Text, kGrey);
  ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x);
  ImGui::TextUnformatted(s);
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
}
// A row of option tiles (one chosen): label on top, a short line under it.
bool tiles(const char* id, int* value, const int* values, const char* const* labels, const char* const* lines, int n) {
  bool changed = false;
  const float gap = 10 * g_s;
  const float w = (ImGui::GetContentRegionAvail().x - gap * (n - 1)) / n;
  const float h = (lines ? 62 : 42) * g_s;
  ImFont* big = pick(g_bold, kBodySizes, 20 * g_s);
  ImFont* smallF = pick(g_body, kBodySizes, 14 * g_s);
  for (int i = 0; i < n; ++i) {
    if (i) ImGui::SameLine(0, gap);
    ImGui::PushID(id);
    ImGui::PushID(i);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##tile", ImVec2(w, h))) {
      *value = values[i];
      changed = true;
    }
    const bool on = *value == values[i], hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), U32(on ? kRedDark : hov ? Rgb(0x30, 0x34, 0x40) : Rgb(0x23, 0x26, 0x2f)), 3 * g_s);
    if (on) {
      dl->AddRect(p, ImVec2(p.x + w, p.y + h), U32(kRedHi), 3 * g_s, 0, 2 * g_s);
      dl->AddRectFilled(ImVec2(p.x, p.y + h - 4 * g_s), ImVec2(p.x + w, p.y + h), U32(kRedHi));
    }
    text_at(dl, big, ImVec2(p.x + 12 * g_s, p.y + 9 * g_s), on ? kWhite : Rgb(0xd0, 0xd2, 0xd8), labels[i]);
    if (lines) text_at(dl, smallF, ImVec2(p.x + 12 * g_s, p.y + 13 * g_s + big->FontSize), on ? Rgb(0xff, 0xd8, 0xda) : kGrey, lines[i]);
    ImGui::PopID();
    ImGui::PopID();
  }
  return changed;
}
void toggle(const char* label, int* v) {
  bool b = *v != 0;
  if (ImGui::Checkbox(label, &b)) *v = b ? 1 : 0;
}


// A folder setting: text box and BROWSE. True when it changed.
bool folder_row(Launcher& l, const char* id, Folder& f, const std::string& now) {
  const bool typed = [&] {
    ImGui::SetNextItemWidth(-ImGui::CalcTextSize(" BROWSE ").x - ImGui::GetStyle().ItemSpacing.x - 2 * ImGui::GetStyle().FramePadding.x);
    return ImGui::InputTextWithHint(id, to_utf8(now).c_str(), f.buf, sizeof f.buf);
  }();
  if (typed) std::snprintf(f.value, 1024, "%s", to_ansi(f.buf).c_str());
  ImGui::SameLine();
  ImGui::PushID(id);
  if (ImGui::Button(" BROWSE ")) SDL_ShowOpenFolderDialog(on_pick, &f, l.window, to_utf8(now).c_str(), false);
  ImGui::PopID();
  return typed;
}

// ---- The disc image ------------------------------------------------------------------------------------
std::string gb(std::uint64_t b) {
  char t[32];
  std::snprintf(t, sizeof t, "%.1f GB", double(b) / 1e9);
  return t;
}
void image_picked(Launcher& l, const char* utf8) {
  if (l.unpack.running) return;
  l.image = open_image(utf8);
  l.imageShown = true;
  l.unpack.error.clear();
  std::snprintf(l.imageTo, sizeof l.imageTo, "%s", free_name(exe_dir() + "game").c_str());
  std::fprintf(stderr, "[launcher] disc image: %s, %u files, %llu bytes\n", l.image.error.empty() ? "good" : l.image.error.c_str(),
               unsigned(l.image.files.size()), static_cast<unsigned long long>(l.image.bytes));
}
void image_poll(Launcher& l) {
  std::string at, to;
  {
    std::lock_guard<std::mutex> lock(l.imagePick.mutex);
    at.swap(l.imagePick.picked);
  }
  {
    std::lock_guard<std::mutex> lock(l.imageDir.mutex);
    to.swap(l.imageDir.picked);
  }
  if (!at.empty()) image_picked(l, at.c_str());
  if (!to.empty() && !l.unpack.running) {
    const std::string a = to_ansi(to);
    if (to_utf8(a) != to) l.unpack.error = "This folder's name has letters the game can't use. Choose another one";
    else {
      l.unpack.error.clear();
      std::snprintf(l.imageTo, sizeof l.imageTo, "%s", free_name(full_path(a) + (a.back() == '\\' ? "" : "\\") + "The Ninth Inning").c_str());
    }
  }
  if (!l.unpack.running || !l.unpack.ended) return;
  l.unpack.thread.join();
  l.unpack.running = false;
  std::fprintf(stderr, "[launcher] unpacking to %s: %s, %.1f s\n", l.unpack.to.c_str(), l.unpack.error.empty() ? "done" : l.unpack.error.c_str(),
               now_s() - l.unpack.t0);
  if (!l.unpack.error.empty()) return;
  // it is the game now; saves made with other game files stay in use (they are looked for beside the game)
  char saves[1200];
  mlb_save_dir(l.s, saves, sizeof saves);
  if (!l.s->save_dir[0] && !std::getenv("MLB_SAVES") && GetFileAttributesA((std::string(saves) + "\\UDATA").c_str()) != INVALID_FILE_ATTRIBUTES)
    std::snprintf(l.s->save_dir, sizeof l.s->save_dir, "%s", saves);
  l.s->game_dir[0] = 0;
  if (_stricmp(game_dir_of(l.s).c_str(), l.unpack.to.c_str())) std::snprintf(l.s->game_dir, sizeof l.s->game_dir, "%s", l.unpack.to.c_str());
  folder_init(l.gameDir, l.s->game_dir);
  check_game(l.game, game_dir_of(l.s));
  l.imageShown = false;
  mlb_settings_save(l.s);
}
void image_section(Launcher& l) {
  Unpacker& u = l.unpack;
  if (u.running) {
    const std::uint64_t done = u.done;
    const double part = u.total ? double(done) / double(u.total) : 0, t = now_s() - u.t0;
    char line[96];
    if (part > 0.02 && part < 1) std::snprintf(line, sizeof line, "%d%%, %d s left", int(part * 100), int(t / part * (1 - part)) + 1);
    else std::snprintf(line, sizeof line, "%d%%", int(part * 100));
    ImGui::TextWrapped("Unpacking %s of %s into %s", gb(done).c_str(), gb(u.total).c_str(), to_utf8(u.to).c_str());
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kRed);
    ImGui::ProgressBar(float(part), ImVec2(-1, 30 * g_s), line);
    ImGui::PopStyleColor();
    // (at the right: UNPACK was at the left, and a double click on it must not stop it again)
    ImGui::SetCursorPosX(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(" STOP ").x - 2 * ImGui::GetStyle().FramePadding.x);
    if (ImGui::Button(" STOP ")) u.stop = true;
    return;
  }
  static const SDL_DialogFileFilter kinds[] = {{"Xbox disc image", "iso;xiso;img;bin"}, {"All files", "*"}};
  if (ImGui::Button(" CHOOSE DISC IMAGE (.ISO) ")) SDL_ShowOpenFileDialog(on_pick, &l.imagePick, l.window, kinds, 2, nullptr, false);
  if (!l.imageShown) {
    note("Unpacked once, about 3.3 GB; the game then runs from the unpacked folder. You can also drop the file on this window.");
    return;
  }
  ImGui::SameLine(0, 16 * g_s);
  ImGui::AlignTextToFramePadding();
  {
    const std::wstring n = l.image.file.substr(l.image.file.find_last_of(L"\\/") + 1);
    std::string t(n.size() * 4 + 1, 0);
    t.resize(std::size_t(WideCharToMultiByte(CP_UTF8, 0, n.c_str(), int(n.size()), &t[0], int(t.size()), nullptr, nullptr)));
    ImGui::TextUnformatted(t.c_str());
  }
  if (!l.image.error.empty()) {
    ImGui::PushStyleColor(ImGuiCol_Text, kGold);
    ImGui::TextWrapped("%s", l.image.error.c_str());
    ImGui::PopStyleColor();
    return;
  }
  ULARGE_INTEGER room{};
  std::string up = l.imageTo;
  up = up.substr(0, up.find_last_of('\\') + 1);
  const bool known = GetDiskFreeSpaceExA(up.c_str(), &room, nullptr, nullptr) != 0;
  const bool fits = !known || room.QuadPart > l.image.bytes + (64ull << 20);
  ImGui::TextWrapped("%s, %s. It goes into %s", l.image.game.title.c_str(), gb(l.image.bytes).c_str(), to_utf8(l.imageTo).c_str());
  if (!fits) ImGui::TextColored(kGold, "Not enough room there: %s free", gb(room.QuadPart).c_str());
  if (!u.error.empty()) ImGui::TextColored(kGold, "%s", u.error.c_str());
  ImGui::BeginDisabled(!fits);
  if (ImGui::Button(" UNPACK ")) u.start(l.image, l.imageTo);
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button(" ANOTHER FOLDER ")) SDL_ShowOpenFolderDialog(on_pick, &l.imageDir, l.window, to_utf8(up).c_str(), false);
}

// ---- Pages ---------------------------------------------------------------------------------------------
void page_game(Launcher& l) {
  MlbSettings& s = *l.s;
  heading("GAME FILES");
  note("Your Major League Baseball 2K5 (Xbox) disc: its image, or a folder with its files (default.xbe and vcdata). "
       "An empty box finds the folder by itself.");
  ImGui::Spacing();
  ImGui::BeginDisabled(l.unpack.running);
  folder_row(l, "##dir", l.gameDir, l.game.dir);
  ImGui::EndDisabled();
  image_section(l);
  ImGui::Spacing();
  if (l.game.ok) {
    ImGui::TextColored(kOk, "Ready");
    ImGui::TextColored(kGrey, "Folder");   ImGui::SameLine(110 * g_s); ImGui::TextUnformatted(to_utf8(l.game.dir).c_str());
    ImGui::TextColored(kGrey, "Title");    ImGui::SameLine(110 * g_s); ImGui::TextUnformatted(l.game.title.c_str());
    ImGui::TextColored(kGrey, "Title ID"); ImGui::SameLine(110 * g_s); ImGui::TextUnformatted(l.game.id.c_str());
    if (!l.game.region.empty()) {
      ImGui::TextColored(kGrey, "Region"); ImGui::SameLine(110 * g_s); ImGui::TextUnformatted(l.game.region.c_str());
    }
  } else {
    ImGui::TextColored(kGold, "%s", l.game.error == "There is no default.xbe" ? "No game files yet" : l.game.error.c_str());
    ImGui::TextColored(kGreyDim, "Looked in %s", to_utf8(l.game.dir).c_str());
  }
  ImGui::Dummy(ImVec2(1, 10 * g_s));
  heading("OPTIONS");
  toggle("Sound on", &s.audio);
  ImGui::SameLine(0, 40 * g_s);
  toggle("Show this launcher when the game starts", &s.show_launcher);
  note("Escape in the game always comes back here. Anything you haven't saved in the game is lost; "
       "a save being written is finished first.");
}

void page_display(Launcher& l) {
  MlbSettings& s = *l.s;
  heading("ASPECT RATIO");
  {
    static const int v[] = {MLB_ASPECT_4_3, MLB_ASPECT_16_9, MLB_ASPECT_STRETCH};
    static const char* const lab[] = {"4:3 STANDARD", "16:9 WIDESCREEN", "STRETCH"};
    static const char* const ln[] = {"The original picture", "The game's 16:9 layout", "Fill the window"};
    if (tiles("aspect", &s.aspect, v, lab, ln, 3)) {  // the window takes the picture's shape
      if (s.aspect == MLB_ASPECT_16_9 && s.window_w * 3 == s.window_h * 4) s.window_h = s.window_w * 9 / 16;
      else if (s.aspect == MLB_ASPECT_4_3 && s.window_w * 9 == s.window_h * 16) s.window_h = s.window_w * 3 / 4;
    }
  }
  note(s.aspect == MLB_ASPECT_16_9
           ? "The Xbox's widescreen setting: the game lays out its menus, HUD and camera for 16:9 (720x480 anamorphic), "
             "shown at 16:9."
           : s.aspect == MLB_ASPECT_STRETCH ? "The 4:3 picture stretched to the window's shape."
                                            : "The 4:3 picture with black bars where the window is wider or taller.");
  ImGui::Dummy(ImVec2(1, 14 * g_s));
  heading("WINDOW");
  {
    static const int v[] = {0, 1};
    static const char* const lab[] = {"WINDOWED", "FULL SCREEN"};
    static const char* const ln[] = {"A window you can resize", "The whole display, borderless"};
    tiles("mode", &s.fullscreen, v, lab, ln, 2);
  }
  ImGui::Spacing();
  if (!s.fullscreen) {
    struct Size { int w, h; };
    static const Size k43[] = {{960, 720}, {1280, 960}, {1440, 1080}, {1600, 1200}, {1920, 1440}};
    static const Size k169[] = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}};
    const Size* list = s.aspect == MLB_ASPECT_16_9 ? k169 : k43;
    const int n = s.aspect == MLB_ASPECT_16_9 ? 4 : 5;
    char cur[32];
    std::snprintf(cur, sizeof cur, "%d x %d", s.window_w, s.window_h);
    ImGui::TextColored(kGrey, "Window size");
    ImGui::SameLine(140 * g_s);
    ImGui::SetNextItemWidth(220 * g_s);
    if (ImGui::BeginCombo("##size", cur)) {
      for (int i = 0; i < n; ++i) {
        char b[32];
        std::snprintf(b, sizeof b, "%d x %d", list[i].w, list[i].h);
        if (ImGui::Selectable(b, s.window_w == list[i].w && s.window_h == list[i].h)) s.window_w = list[i].w, s.window_h = list[i].h;
      }
      ImGui::EndCombo();
    }
    note("The window can also be resized by its edges; the picture keeps its aspect ratio.");
  }
}

void page_graphics(Launcher& l) {
  MlbSettings& s = *l.s;
  heading("RESOLUTION");
  {
    const int bw = s.aspect == MLB_ASPECT_16_9 ? 720 : 640;
    static const int v[] = {0, 1, 2, 3, 4, 6};
    static const char* const lab[] = {"AUTO", "1x", "2x", "3x", "4x", "6x"};
    static char lines[6][32];
    std::snprintf(lines[0], sizeof lines[0], "Fit the window");
    for (int i = 1; i < 6; ++i) std::snprintf(lines[i], sizeof lines[i], "%dx%d", bw * v[i], 480 * v[i]);
    const char* ln[6] = {lines[0], lines[1], lines[2], lines[3], lines[4], lines[5]};
    tiles("scale", &s.scale, v, lab, ln, 6);
  }
  note("The game drawn at a multiple of the Xbox's own resolution: sharper edges and text, the same picture. "
       "AUTO matches the window's size (full screen 1080p: 3x).");
  ImGui::Dummy(ImVec2(1, 10 * g_s));
  heading("ANTIALIASING");
  {
    int v[4];
    const char* lab[4];
    const char* ln[4];
    static const char* const names[] = {"OFF", "2x MSAA", "4x MSAA", "8x MSAA"};
    static const char* const lines[] = {"As the Xbox drew it", "Smoother edges", "Smooth edges", "Smoothest edges"};
    int n = 0;
    for (int m : l.msaaModes) {
      const int k = m == 1 ? 0 : m == 2 ? 1 : m == 4 ? 2 : 3;
      v[n] = m; lab[n] = names[k]; ln[n] = lines[k]; ++n;
    }
    tiles("msaa", &s.msaa, v, lab, ln, n);
  }
  note("Multisampling: every edge sampled several times, on top of the resolution.");
  ImGui::Dummy(ImVec2(1, 10 * g_s));
  heading("ANISOTROPIC FILTERING");
  {
    static const int v[] = {1, 2, 4, 8, 16};
    static const char* const lab[] = {"OFF", "2x", "4x", "8x", "16x"};
    static const char* const ln[] = {"The game's own", "", "", "", "Sharpest"};
    tiles("aniso", &s.aniso, v, lab, ln, 5);
  }
  note("Keeps textures seen at a steep angle sharp: the grass, the base lines and the stands.");
}

void page_music(Launcher& l) {
  heading("YOUR MUSIC");
  note("Songs for the game. Each folder in here is a soundtrack; loose songs become \"My Music\". "
       "mp3, m4a, flac, wav and wma (ogg and opus where Windows can read them).");
  ImGui::Spacing();
  folder_row(l, "##music", l.musicDir, music_dir_of(l.s));
  ImGui::Spacing();
  if (l.songs)
    ImGui::TextColored(kOk, "%d song%s in %d soundtrack%s", l.songs, l.songs == 1 ? "" : "s", l.soundtracks, l.soundtracks == 1 ? "" : "s");
  else
    ImGui::TextColored(kGold, l.musicExists ? "No songs in this folder yet" : "This folder doesn't exist");
  ImGui::Spacing();
  if (ImGui::Button(" OPEN THE FOLDER ")) {
    const std::string dir = music_dir_of(l.s);
    CreateDirectoryA(dir.c_str(), nullptr);
    ShellExecuteA(nullptr, "explore", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
  ImGui::Dummy(ImVec2(1, 10 * g_s));
  heading("IN THE GAME");
  note("New songs are converted once, when the game starts. In the game, Stadium Soundtracks and Player Soundtracks "
       "can then use them: for a stadium's moments, or as a batter's walk-up song.");
  note("Adding songs later is safe. Taking songs away moves the ones after them in the game's list.");
}

void page_controls(Launcher& l) {
  (void)l;
  heading("KEYBOARD");
  ImGui::PushFont(pick(g_body, kBodySizes, 16 * g_s));
  if (ImGui::BeginTable("keys", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame)) {
    ImGui::TableSetupColumn("Key");
    ImGui::TableSetupColumn("Xbox controller");
    ImGui::TableSetupColumn("Key");
    ImGui::TableSetupColumn("Xbox controller");
    ImGui::TableHeadersRow();
    std::vector<std::pair<std::string, std::string>> rows;
    for (std::size_t i = 0; i < xbox_key_map_count; ++i) rows.emplace_back(xbox_key_map[i].keys, xbox_key_map[i].guest);
    rows.emplace_back("Escape", "Back to this launcher");
    rows.emplace_back("F11", "Full screen on / off");
    const std::size_t half = (rows.size() + 1) / 2;
    for (std::size_t r = 0; r < half; ++r) {
      ImGui::TableNextRow();
      for (int c = 0; c < 2; ++c) {
        const std::size_t i = r + c * half;
        if (i >= rows.size()) break;
        ImGui::TableSetColumnIndex(c * 2);
        ImGui::TextColored(kGold, "%s", rows[i].first.c_str());
        ImGui::TableSetColumnIndex(c * 2 + 1);
        ImGui::TextUnformatted(rows[i].second.c_str());
      }
    }
    ImGui::EndTable();
  }
  ImGui::PopFont();
  ImGui::Dummy(ImVec2(1, 10 * g_s));
  heading("GAMEPADS");
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  if (!count) note("None connected. Pads connected later are picked up in the game (ports 1-4 in the order they appear).");
  for (int i = 0; i < count; ++i) {
    const char* name = SDL_GetGamepadNameForID(ids[i]);
    ImGui::TextColored(kOk, "Port %d", i + 1);
    ImGui::SameLine(90 * g_s);
    ImGui::TextUnformatted(name ? name : "Gamepad");
  }
  SDL_free(ids);
  if (count) note("A south, B east, X west, Y north; Black / White on the shoulder buttons; triggers as triggers.");
}


// ---- The frame -----------------------------------------------------------------------------------------
void draw_launcher(Launcher& l, double t, double testKickoffAt) {
  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 sz = io.DisplaySize;
  g_s = std::clamp(std::min(sz.y / 720.0f, sz.x / 1120.0f), 0.6f, 3.0f);
  ImDrawList* bg = ImGui::GetBackgroundDrawList();
  draw_backdrop(bg, sz, t);
  draw_header(bg, sz, l);

  const float top = 140 * g_s, left = 48 * g_s, navW = 250 * g_s, bottom = sz.y - 120 * g_s;
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(sz);
  ImGui::Begin("##launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImDrawList* dl = ImGui::GetWindowDrawList();

  // navigation: one block per page, red bar on the chosen one
  ImFont* navF = pick(g_bold, kBodySizes, 20 * g_s);
  ImFont* navS = pick(g_body, kBodySizes, 14 * g_s);
  for (int i = 0; i < PageCount; ++i) {
    const float h = 64 * g_s;
    const ImVec2 p(left, top + i * (h + 8 * g_s));
    ImGui::SetCursorScreenPos(p);
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("##nav", ImVec2(navW, h))) l.page = i;
    if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown)) l.page = i;
    ImGui::PopID();
    const bool on = l.page == i, hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + navW, p.y + h), U32(on ? kPanelHi : hov ? Rgb(0x1c, 0x1f, 0x27) : kPanel));
    if (on) dl->AddRectFilled(p, ImVec2(p.x + 6 * g_s, p.y + h), U32(kRed));
    text_at(dl, navF, ImVec2(p.x + 22 * g_s, p.y + 10 * g_s), on ? kWhite : Rgb(0xc8, 0xca, 0xd0), kPageNames[i]);
    text_at(dl, navS, ImVec2(p.x + 22 * g_s, p.y + 14 * g_s + navF->FontSize), kGrey, kPageBlurbs[i]);
  }

  // the page
  const ImVec2 pa(left + navW + 20 * g_s, top), pb(sz.x - 48 * g_s, bottom);
  dl->AddRectFilled(pa, pb, U32(kPanel));
  dl->AddRectFilled(pa, ImVec2(pb.x, pa.y + 3 * g_s), U32(kRed));
  ImGui::SetCursorScreenPos(ImVec2(pa.x + 28 * g_s, pa.y + 24 * g_s));
  ImGui::BeginChild("##page", ImVec2(pb.x - pa.x - 56 * g_s, pb.y - pa.y - 40 * g_s), ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoBackground);
  ImGui::PushFont(pick(g_body, kBodySizes, 17 * g_s));
  switch (l.page) {
    case PageGame: page_game(l); break;
    case PageDisplay: page_display(l); break;
    case PageGraphics: page_graphics(l); break;
    case PageMusic: page_music(l); break;
    default: page_controls(l); break;
  }
  ImGui::PopFont();
  ImGui::EndChild();

  const bool can = l.game.ok && !l.unpack.running;
  // the bottom bar: a summary, QUIT and PLAY BALL
  {
    ImFont* f = pick(g_body, kBodySizes, 15 * g_s);
    const MlbSettings& s = *l.s;
    char line[256];
    std::snprintf(line, sizeof line, "%s   |   %s   |   Res %s   |   AA %s   |   AF %s   |   Sound %s",
                  s.aspect == MLB_ASPECT_16_9 ? "16:9 widescreen" : s.aspect == MLB_ASPECT_STRETCH ? "Stretched" : "4:3",
                  s.fullscreen ? "Full screen" : (std::to_string(s.window_w) + " x " + std::to_string(s.window_h)).c_str(),
                  s.scale ? (std::to_string(s.scale) + "x").c_str() : "auto", s.msaa > 1 ? (std::to_string(s.msaa) + "x").c_str() : "off",
                  s.aniso > 1 ? (std::to_string(s.aniso) + "x").c_str() : "off", s.audio ? "on" : "off");
    const float by = bottom + 28 * g_s;
    // (the summary is drawn over the grass: a dark plate under it)
    const ImVec2 lsz = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0, line);
    dl->AddRectFilled(ImVec2(left, by + 4 * g_s), ImVec2(left + lsz.x + 24 * g_s, by + 34 * g_s), U32(Rgb(0, 0, 0, 0.55f)), 3 * g_s);
    text_at(dl, f, ImVec2(left + 12 * g_s, by + 19 * g_s - lsz.y * 0.5f), Rgb(0xdd, 0xdf, 0xe4), line);

    ImFont* big = pick(g_title, kTitleSizes, 30 * g_s);
    const ImVec2 ks(230 * g_s, 60 * g_s), qs(130 * g_s, 60 * g_s);
    const ImVec2 kp(sz.x - 48 * g_s - ks.x, bottom + 16 * g_s), qp(kp.x - 14 * g_s - qs.x, kp.y);
    ImGui::SetCursorScreenPos(qp);
    if (ImGui::InvisibleButton("##quit", qs)) l.quit = true;
    const bool qh = ImGui::IsItemHovered();
    dl->AddRectFilled(qp, ImVec2(qp.x + qs.x, qp.y + qs.y), U32(qh ? Rgb(0x3a, 0x3e, 0x4b) : Rgb(0x23, 0x26, 0x2f, 0.96f)), 3 * g_s);
    ImFont* qf = pick(g_bold, kBodySizes, 20 * g_s);
    const ImVec2 qts = qf->CalcTextSizeA(qf->FontSize, FLT_MAX, 0, "QUIT");
    text_at(dl, qf, ImVec2(qp.x + (qs.x - qts.x) * 0.5f, qp.y + (qs.y - qts.y) * 0.5f), kWhite, "QUIT");

    ImGui::SetCursorScreenPos(kp);
    ImGui::BeginDisabled(!can);
    if (ImGui::InvisibleButton("##kickoff", ks)) l.kickoff = true;
    ImGui::EndDisabled();
    const bool kh = ImGui::IsItemHovered() && can;
    const float pulse = can ? 0.5f + 0.5f * float(std::sin(t * 3.0)) : 0.0f;
    dl->AddRectFilled(ImVec2(kp.x - 4 * g_s, kp.y - 4 * g_s), ImVec2(kp.x + ks.x + 4 * g_s, kp.y + ks.y + 4 * g_s),
                      U32(Rgb(0xe8, 0x24, 0x2e, 0.25f * pulse)), 5 * g_s);
    dl->AddRectFilled(kp, ImVec2(kp.x + ks.x, kp.y + ks.y), U32(!can ? Rgb(0x3a, 0x3e, 0x4b) : kh ? kRedHi : kRed), 3 * g_s);
    const ImVec2 kts = big->CalcTextSizeA(big->FontSize, FLT_MAX, 0, "PLAY BALL");
    text_at(dl, big, ImVec2(kp.x + (ks.x - kts.x) * 0.5f, kp.y + (ks.y - kts.y) * 0.5f), can ? kWhite : kGrey, "PLAY BALL");
  }
  ImGui::End();

  // keys: Enter = PLAY BALL, gamepad Start too; Left / Right shoulders change page
  if (can && (ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) ||
                    (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && !ImGui::GetIO().WantTextInput)))
    l.kickoff = true;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) l.page = (l.page + PageCount - 1) % PageCount;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) l.page = (l.page + 1) % PageCount;
  if (testKickoffAt >= 0 && t >= testKickoffAt) l.kickoff = true;
}

int clamp_choice(int v, std::initializer_list<int> allowed, int fallback) {
  for (int a : allowed)
    if (a == v) return v;
  return fallback;
}

}  // namespace

// ---- Settings file -------------------------------------------------------------------------------------
extern "C" void mlb_settings_load(MlbSettings* s) {
  std::memset(s, 0, sizeof *s);
  s->window_w = 1280; s->window_h = 960;
  s->aspect = MLB_ASPECT_4_3;
  s->msaa = 1; s->aniso = 1; s->scale = 0;
  s->audio = 1; s->show_launcher = 1;
  std::ifstream f(ini_path());
  std::string line;
  while (std::getline(f, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    const std::size_t eq = line.find('=');
    if (eq == std::string::npos || line[0] == ';' || line[0] == '#') continue;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    const int n = std::atoi(v.c_str());
    if (k == "game") std::snprintf(s->game_dir, sizeof s->game_dir, "%s", v.c_str());
    else if (k == "saves") std::snprintf(s->save_dir, sizeof s->save_dir, "%s", v.c_str());
    else if (k == "music") std::snprintf(s->music_dir, sizeof s->music_dir, "%s", v.c_str());
    else if (k == "fullscreen") s->fullscreen = n != 0;
    else if (k == "window") { int w = 0, h = 0; if (std::sscanf(v.c_str(), "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) s->window_w = w, s->window_h = h; }
    else if (k == "aspect") s->aspect = v == "16:9" ? MLB_ASPECT_16_9 : v == "stretch" ? MLB_ASPECT_STRETCH : MLB_ASPECT_4_3;
    else if (k == "msaa") s->msaa = clamp_choice(n, {1, 2, 4, 8}, 1);
    else if (k == "aniso") s->aniso = clamp_choice(n, {1, 2, 4, 8, 16}, 1);
    else if (k == "resolution") s->scale = v == "auto" ? 0 : std::clamp(n, 1, 8);
    else if (k == "audio") s->audio = n != 0;
    else if (k == "launcher") s->show_launcher = n != 0;
  }
}

extern "C" void mlb_settings_save(const MlbSettings* s) {
  const std::string tmp = ini_path() + ".tmp";  // a whole file or none
  std::ofstream f(tmp, std::ios::trunc);
  if (f) {
    f << "; Major League Baseball 2K5 (PC) settings, written by the launcher\n";
    f << "game=" << s->game_dir << "\n";
    f << "saves=" << s->save_dir << "\n";
    f << "music=" << s->music_dir << "\n";
    f << "fullscreen=" << (s->fullscreen ? 1 : 0) << "\n";
    f << "window=" << s->window_w << "x" << s->window_h << "\n";
    f << "aspect=" << (s->aspect == MLB_ASPECT_16_9 ? "16:9" : s->aspect == MLB_ASPECT_STRETCH ? "stretch" : "4:3") << "\n";
    f << "resolution=" << (s->scale ? std::to_string(s->scale) : "auto") << "\n";
    f << "msaa=" << s->msaa << "\n";
    f << "aniso=" << s->aniso << "\n";
    f << "audio=" << (s->audio ? 1 : 0) << "\n";
    f << "launcher=" << (s->show_launcher ? 1 : 0) << "\n";
    f.close();
  }
  if (!f || !MoveFileExA(tmp.c_str(), ini_path().c_str(), MOVEFILE_REPLACE_EXISTING))
    std::fprintf(stderr, "[launcher] could not write %s\n", ini_path().c_str());
}

// game=, MLB_GAME, `game` beside the exe, or a game_files folder in one of the folders above it.
extern "C" void mlb_game_dir(const MlbSettings* s, char* out, int size) {
  std::string d;
  const char* env = std::getenv("MLB_GAME");
  if (s->game_dir[0]) d = s->game_dir;
  else if (env && *env) d = env;
  else {
    const std::string first = exe_dir() + "game";
    d = first;
    std::string up = exe_dir();
    for (int i = 0; i < 6 && !file_exists(d + "\\default.xbe") && up.size() > 3; ++i) {
      d = up + "game_files";
      up = up.substr(0, up.find_last_of('\\', up.size() - 2) + 1);
    }
    if (!file_exists(d + "\\default.xbe")) d = first;
  }
  std::snprintf(out, std::size_t(size), "%s", full_path(d).c_str());
}
static void beside_game(const MlbSettings* s, const char* env, const char* set, const char* name, char* out, int size) {
  const char* e = std::getenv(env);
  std::string d;
  if (e && *e) d = e;  // (tests keep their own saves and songs)
  else if (*set) d = set;
  else d = game_dir_of(s) + "\\..\\" + name;
  std::snprintf(out, std::size_t(size), "%s", full_path(d).c_str());
}
extern "C" void mlb_save_dir(const MlbSettings* s, char* out, int size) { beside_game(s, "MLB_SAVES", s->save_dir, "saves", out, size); }
extern "C" void mlb_music_dir(const MlbSettings* s, char* out, int size) { beside_game(s, "MLB_MUSIC", s->music_dir, "music", out, size); }

// MLB_LAUNCHER_MOUSE (launcher.h): the scripted mouse, on top of whatever SDL reported this frame.
static std::string g_testShot;
static void test_mouse(double t) {
  struct Ev { double at; std::string what; float x, y; };
  static std::vector<Ev> evs;
  static bool read = false;
  static std::size_t next = 0;
  static float mx = -1, my = -1;
  if (!read) {
    read = true;
    if (const char* e = std::getenv("MLB_LAUNCHER_MOUSE")) {
      std::string s = e;
      for (std::size_t p = 0; p < s.size();) {
        const std::size_t q = std::min(s.find(',', p), s.size());
        const std::string one = s.substr(p, q - p);
        p = q + 1;
        const std::size_t c1 = one.find(':'), c2 = one.find(':', c1 + 1);
        if (c1 == std::string::npos || c2 == std::string::npos) continue;
        Ev v{std::atof(one.c_str()) / 1000.0, one.substr(c1 + 1, c2 - c1 - 1), 0, 0};
        if (v.what == "type" || v.what == "shot") v.what += one.substr(c2);
        else std::sscanf(one.c_str() + c2, ":%f:%f", &v.x, &v.y);
        evs.push_back(v);
      }
    }
  }
  if (evs.empty()) return;
  ImGuiIO& io = ImGui::GetIO();
  int button = -1;
  if (next < evs.size() && t >= evs[next].at) {
    const Ev& v = evs[next++];
    if (v.what.rfind("type:", 0) == 0) io.AddInputCharactersUTF8(v.what.c_str() + 5);
    else if (v.what.rfind("shot:", 0) == 0) g_testShot = v.what.substr(5);
    else mx = v.x, my = v.y, button = v.what == "down" ? 1 : v.what == "up" ? 0 : -1;
  }
  io.AddMousePosEvent(mx, my);
  if (button >= 0) io.AddMouseButtonEvent(0, button == 1);
}

// ---- The loop ------------------------------------------------------------------------------------------
extern "C" int mlb_launcher_run(MlbSettings* s) {
  Launcher l;
  l.s = s;
  l.window = static_cast<SDL_Window*>(gfx_window());
  folder_init(l.gameDir, s->game_dir);
  folder_init(l.musicDir, s->music_dir);
  check_game(l.game, game_dir_of(s));
  l.t0 = now_s();
  {
    auto* dev = static_cast<ID3D11Device*>(gfx_d3d_device());
    l.msaaModes.push_back(1);
    for (UINT m : {2u, 4u, 8u}) {
      UINT q1 = 0, q2 = 0;
      dev->CheckMultisampleQualityLevels(DXGI_FORMAT_B8G8R8A8_UNORM, m, &q1);
      dev->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT, m, &q2);
      if (q1 && q2) l.msaaModes.push_back(int(m));
    }
    if (std::find(l.msaaModes.begin(), l.msaaModes.end(), s->msaa) == l.msaaModes.end()) s->msaa = l.msaaModes.back();
  }
  double testKickoffAt = -1;
  bool testQuit = false;
  if (const char* lt = std::getenv("MLB_LAUNCHER_TEST")) {
    testKickoffAt = std::atof(lt);
    if (const char* c = std::strchr(lt, ':')) l.page = std::clamp(std::atoi(c + 1), 0, PageCount - 1);
    testQuit = std::strstr(lt, "quit") != nullptr;   // <s>:<page>:quit = QUIT instead of PLAY BALL
  }
  std::fprintf(stderr, "[launcher] open: game %s (%s)\n", l.game.dir.c_str(), l.game.ok ? l.game.title.c_str() : l.game.error.c_str());

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
  io.IniFilename = nullptr;  // (no imgui.ini next to the game)
  load_fonts();
  apply_style();
  ImGui_ImplSDL3_InitForD3D(l.window);
  ImGui_ImplDX11_Init(static_cast<ID3D11Device*>(gfx_d3d_device()), static_cast<ID3D11DeviceContext*>(gfx_d3d_context()));

  if (const char* im = SDL_getenv("MLB_LAUNCHER_IMAGE")) image_picked(l, im);  // (SDL's: UTF-8)

  bool closed = false;
  while (!l.kickoff && !l.quit && !closed) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      ImGui_ImplSDL3_ProcessEvent(&e);
      if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) closed = true;
      if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) gfx_window_resized();
      if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) l.page = PageGame, image_picked(l, e.drop.data);
    }
    image_poll(l);
    folder_poll(l.gameDir);
    folder_poll(l.musicDir);
    if (l.page == PageMusic) count_songs(l, now_s() - l.t0);
    if (game_dir_of(s) != l.game.dir) check_game(l.game, game_dir_of(s));
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    const double t = now_s() - l.t0;
    test_mouse(t);
    ImGui::NewFrame();
    draw_launcher(l, t, testKickoffAt);
    if (testQuit && l.kickoff) l.kickoff = false, l.quit = true;
    ImGui::Render();
    gfx_ui_frame_begin();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    if (!g_testShot.empty()) gfx_save_backbuffer_bmp(g_testShot.c_str()), g_testShot.clear();
    if (const char* shot = std::getenv("MLB_LAUNCHER_SHOT"); shot && testKickoffAt >= 0 && t + 0.1 >= testKickoffAt) {
      static bool saved = false;
      if (!saved && gfx_save_backbuffer_bmp(shot)) {
        saved = true;
        std::fprintf(stderr, "[launcher] frame saved to %s\n", shot);
      }
    }
    gfx_ui_frame_end();
  }
  if (l.unpack.running) l.unpack.cancel();
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  mlb_settings_save(s);
  if (l.kickoff) {
    std::fprintf(stderr, "[launcher] play ball: %s, aspect %d, %s %dx%d, resolution %d, msaa %d, aniso %d, audio %d\n",
                 l.game.dir.c_str(), s->aspect, s->fullscreen ? "full screen" : "window", s->window_w, s->window_h, s->scale,
                 s->msaa, s->aniso, s->audio);
    return 1;
  }
  std::fprintf(stderr, "[launcher] %s\n", closed ? "window closed" : "quit");
  return 0;
}
