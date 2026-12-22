// SPDX-License-Identifier: GPL-3.0-or-later
// ROM Volume plugin for Visual Pinball X 10.9
//
// Adjusts the volume of the table's ROM sound only (not the PuP videos, backglass sounds, table
// sounds or exciters), per table, from the in-game menu or with remappable keys.
//
// How: controller plugins (PinMAME, AltSound, VPMU...) broadcast their sound as AudioUpdate
// messages, each holding a volume, which VPX's audio mixer plays. Subscribers are called in
// subscription order, and plugins are loaded before VPX creates its mixer, so this plugin's
// OnAudioBefore sees each message first and scales its volume. OnAudioAfter, subscribed at game
// start (after the mixer), puts the original value back, in case a sender reuses its message.
// The ROM is never touched, so this works the same for every manufacturer.
//
// VPX applies a square root loudness curve to that volume. The level is squared here so that the
// percentage is the actual amplitude: 50% = -6 dB, 200% = +6 dB.
//
// SPIKE 2 VPX app: its tables run in VPX too (the Legacy build), but its engine plays the game's sound
// itself, so there is no AudioUpdate message. The engine rereads the app's audio.json every half second
// and applies its gain (0-1), so the level is written there. When the table ends, the app's own volume
// (setup.json) is put back.

#include "VPXPlugin.h"
#include "ControllerPlugin.h"
#include "LoggingPlugin.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

using namespace std::string_literals;

namespace ROMVolume {

static const MsgPluginAPI* msgApi = nullptr;
static VPXPluginAPI* vpxApi = nullptr;
static uint32_t endpointId = 0;
static unsigned int onGameStartId = 0, onGameEndId = 0, onAudioUpdateId = 0;

LPI_USE_CPP();
#define LOGI ROMVolume::LPI_LOGI_CPP
#define LOGW ROMVolume::LPI_LOGW_CPP
LPI_IMPLEMENT_CPP

static constexpr int MAX_LEVEL = 200;

static float GetLevel(); static void SetLevel(float v);
static int GetMute(); static void SetMute(int v);
MSGPI_FLOAT_SETTING(levelProp, "RomVolume", "ROM volume (%)", "Volume of this table's ROM sound (saved per table). 100 = normal", true, 0.f, 200.f, 5.f, 100.f, GetLevel, SetLevel);
MSGPI_BOOL_SETTING(muteProp, "RomMute", "Mute ROM", "Silences the ROM sound until turned off or the table is closed", true, false, GetMute, SetMute);
MSGPI_BOOL_VAL_SETTING(overlayProp, "Overlay", "Show level", "Show the level on the playfield when a ROM volume key is pressed", true, true);

///////////////////////////////////////////////////////////////////////////////
// Helpers

static std::string Trim(const std::string& s)
{
   size_t a = 0, b = s.size();
   while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
   while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
   return s.substr(a, b - a);
}

static std::string Lower(std::string s)
{
   std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return s;
}

static std::vector<std::string> Split(const std::string& s, char sep)
{
   std::vector<std::string> out;
   std::istringstream ss(s);
   for (std::string part; std::getline(ss, part, sep);)
      out.push_back(Trim(part));
   return out;
}

static int ParseIntOr(const std::string& s, int def)
{
   try { return std::stoi(Trim(s)); } catch (...) { return def; }
}

static std::filesystem::path PluginFolder()
{
   HMODULE hm = nullptr;
   GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&PluginFolder), &hm);
   wchar_t buf[MAX_PATH * 4] = {};
   GetModuleFileNameW(hm, buf, static_cast<DWORD>(std::size(buf)));
   return std::filesystem::path(buf).parent_path();
}

// File name without folder and extension, kept as the UTF-8 bytes VPX gives
static std::string TableName(const char* path)
{
   std::string s = path ? path : "";
   if (const size_t slash = s.find_last_of("\\/"); slash != std::string::npos) s.erase(0, slash + 1);
   if (const size_t dot = s.rfind('.'); dot != std::string::npos) s.erase(dot);
   return s;
}

///////////////////////////////////////////////////////////////////////////////
// romvolume.ini (setup) and romlevels.ini (levels per table)

struct Settings
{
   int step = 5;
   int def = 100;
   std::vector<std::string> sources { "pinmame", "altsound", "vpmu" }; // plugin ids, lower case
   std::map<std::string, std::string> keys;                            // lower case name -> key text
};

static Settings settings;
static std::vector<std::pair<std::string, int>> levels; // file order
static std::string table;                               // table being played, empty = none
static int level = 100;                                 // its level
static bool muted = false;
static std::filesystem::path dataFolder;               // holds romvolume.ini and romlevels.ini

static void LoadSettings()
{
   settings = Settings {};
   if (dataFolder.empty())
      dataFolder = PluginFolder();
   std::ifstream f(dataFolder / "romvolume.ini");
   std::string line, section, folder;
   while (std::getline(f, line))
   {
      line = Trim(line);
      if (line.empty() || line[0] == ';' || line[0] == '#')
         continue;
      if (line[0] == '[') { section = Lower(line); continue; }
      const size_t eq = line.find('=');
      if (eq == std::string::npos)
         continue;
      const std::string key = Lower(Trim(line.substr(0, eq))), val = Trim(line.substr(eq + 1));
      if (section == "[keys]") settings.keys[key] = val;
      else if (key == "folder") folder = val;
      else if (key == "step") settings.step = std::clamp(ParseIntOr(val, 5), 1, 50);
      else if (key == "default") settings.def = std::clamp(ParseIntOr(val, 100), 0, MAX_LEVEL);
      else if (key == "sources") settings.sources = Split(Lower(val), ',');
   }
   // Folder: use the settings and levels of another install (the Legacy VPX uses those of VPX 10.9)
   if (!folder.empty() && dataFolder == PluginFolder())
   {
      std::error_code ec;
      if (std::filesystem::exists(std::filesystem::path(folder) / "romvolume.ini", ec) && !std::filesystem::equivalent(folder, dataFolder, ec))
      {
         dataFolder = folder;
         LoadSettings();
      }
      else
         LOGW("Folder has no romvolume.ini, using this one: "s + folder);
   }
}

static void LoadLevels()
{
   levels.clear();
   std::ifstream f(dataFolder / "romlevels.ini");
   std::string line;
   while (std::getline(f, line))
   {
      const size_t tab = line.rfind('\t');
      if (line.empty() || line[0] == '#' || tab == std::string::npos)
         continue;
      const int v = ParseIntOr(line.substr(tab + 1), -1);
      if (v >= 0)
         levels.emplace_back(line.substr(0, tab), std::min(v, MAX_LEVEL));
   }
}

static void SaveLevel()
{
   const auto it = std::find_if(levels.begin(), levels.end(), [](const auto& row) { return Lower(row.first) == Lower(table); });
   if (it != levels.end()) it->second = level;
   else levels.emplace_back(table, level);
   const std::filesystem::path path = dataFolder / "romlevels.ini", tmp = dataFolder / "romlevels.ini.tmp";
   std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
   f << "# ROM volume per table, in percent: table file name <tab> level. Changed from the game.\n";
   for (const auto& [name, v] : levels)
      f << name << '\t' << v << '\n';
   f.close();
   std::error_code ec;
   if (f) std::filesystem::rename(tmp, path, ec);
   if (!f || ec) LOGW("Cannot save the ROM volume to "s + path.string());
}

///////////////////////////////////////////////////////////////////////////////
// SPIKE 2 VPX app

static bool spike2 = false;     // the running table was started by the app
static int spike2Volume = 100;  // the app's own volume, for all its tables

static std::filesystem::path EnvPath(const wchar_t* name)
{
   wchar_t buf[MAX_PATH * 4] = {};
   const DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
   return n > 0 && n < std::size(buf) ? std::filesystem::path(buf) : std::filesystem::path();
}

static std::filesystem::path Spike2Folder() { return EnvPath(L"LOCALAPPDATA") / "Spike2Vpx"; }

static int MaxLevel() // the app cannot go above its own 100%
{
   return !spike2 ? MAX_LEVEL : spike2Volume <= 50 ? MAX_LEVEL : 10000 / spike2Volume;
}

static void WriteSpike2Gain(float gain)
{
   const std::filesystem::path path = Spike2Folder() / "audio.json", tmp = Spike2Folder() / "audio.json.romvolume.tmp";
   char text[64];
   snprintf(text, sizeof(text), "{\"gain\": %.3f, \"muted\": %s}", std::clamp(gain, 0.f, 1.f), gain <= 0.f ? "true" : "false");
   {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      f << text;
   }
   // The engine may be reading the file at this very moment
   for (int i = 0; i < 20; i++, Sleep(5))
      if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
         return;
   LOGW("Cannot write the SPIKE 2 app volume to "s + path.string());
}

static void ApplySpike2()
{
   if (spike2)
      WriteSpike2Gain(muted ? 0.f : spike2Volume * level / 10000.f);
}

static void StartSpike2()
{
   spike2 = !EnvPath(L"PAD_NATIVE_SESSION").empty(); // set by the app for the VPX it starts
   if (!spike2)
      return;
   std::ifstream f(Spike2Folder() / "setup.json", std::ios::binary);
   std::stringstream s;
   s << f.rdbuf();
   const std::string text = s.str();
   std::smatch m;
   static const std::regex volume(R"rx("volume"\s*:\s*([0-9]{1,3}))rx");
   spike2Volume = std::regex_search(text, m, volume) ? std::clamp(ParseIntOr(m[1].str(), 100), 0, 100) : 100;
}

static void EndSpike2()
{
   if (spike2)
      WriteSpike2Gain(spike2Volume / 100.f);
   spike2 = false;
}

///////////////////////////////////////////////////////////////////////////////
// Level

static float GetLevel() { return static_cast<float>(table.empty() ? 100 : level); }
static int GetMute() { return muted ? 1 : 0; }

// VPX also calls the setters outside of a game, with the values of its own settings file: ignored
static void SetLevel(float v)
{
   const int n = std::clamp(static_cast<int>(std::lround(v)), 0, MaxLevel());
   if (table.empty() || n == level)
      return;
   level = n;
   SaveLevel();
   ApplySpike2();
}
static void SetMute(int v)
{
   if (table.empty() || (v != 0) == muted)
      return;
   muted = v != 0;
   ApplySpike2();
}

///////////////////////////////////////////////////////////////////////////////
// Sound (these run on the VPX main thread, like everything that uses the state above)

static std::map<uint32_t, bool> isRomEndpoint; // plugin endpoint -> its sound is the ROM's
static AudioUpdateMsg* scaledMsg = nullptr;
static float originalVolume = 1.f;
static bool afterSubscribed = false;

static bool IsRom(uint32_t endpoint)
{
   if (const auto it = isRomEndpoint.find(endpoint); it != isRomEndpoint.end())
      return it->second;
   MsgEndpointInfo info {};
   msgApi->GetEndpointInfo(endpoint, &info);
   const std::string id = info.id ? info.id : "";
   const bool rom = std::find(settings.sources.begin(), settings.sources.end(), Lower(id)) != settings.sources.end();
   LOGI("Sound from plugin "s + id + (rom ? ": ROM, volume " + std::to_string(level) + "%" : ": not the ROM, left as it is"));
   return isRomEndpoint[endpoint] = rom;
}

static void MSGPIAPI OnAudioBefore(const unsigned int, void*, void* msgData)
{
   scaledMsg = nullptr;
   AudioUpdateMsg* const msg = static_cast<AudioUpdateMsg*>(msgData);
   if (table.empty() || msg == nullptr || msg->buffer == nullptr || !IsRom(msg->sourceId.endpointId))
      return;
   const float gain = muted ? 0.f : level / 100.f;
   scaledMsg = msg;
   originalVolume = msg->volume;
   msg->volume *= gain * gain; // squared: see the header
}

static void MSGPIAPI OnAudioAfter(const unsigned int, void*, void* msgData)
{
   if (scaledMsg != nullptr && scaledMsg == msgData)
      scaledMsg->volume = originalVolume;
   scaledMsg = nullptr;
}

///////////////////////////////////////////////////////////////////////////////
// Keys: system-wide hotkeys, active while a table runs

enum { HK_Up = 1, HK_Down, HK_Mute };
struct HotkeyDef { int id; const char* name; const char* def; };
static const HotkeyDef hotkeyDefs[] = { { HK_Up, "RomUp", "Windows+F6" }, { HK_Down, "RomDown", "Windows+F5" }, { HK_Mute, "RomMute", "Windows+F4" } };

// "Shift+Ctrl+VolumeUp" -> modifiers + virtual key. False for "None", empty or unknown.
static bool ParseHotkey(const std::string& text, UINT& mods, UINT& vk)
{
   mods = 0; vk = 0;
   static const std::map<std::string, UINT> names = {
      { "volumeup", VK_VOLUME_UP }, { "volumedown", VK_VOLUME_DOWN }, { "volumemute", VK_VOLUME_MUTE },
      { "medianext", VK_MEDIA_NEXT_TRACK }, { "mediaprevious", VK_MEDIA_PREV_TRACK }, { "mediaplaypause", VK_MEDIA_PLAY_PAUSE }, { "mediastop", VK_MEDIA_STOP },
      { "space", VK_SPACE }, { "enter", VK_RETURN }, { "tab", VK_TAB }, { "escape", VK_ESCAPE },
      { "insert", VK_INSERT }, { "delete", VK_DELETE }, { "home", VK_HOME }, { "end", VK_END }, { "pageup", VK_PRIOR }, { "pagedown", VK_NEXT },
      { "up", VK_UP }, { "down", VK_DOWN }, { "left", VK_LEFT }, { "right", VK_RIGHT }, { "pause", VK_PAUSE }, { "scrolllock", VK_SCROLL },
      { "add", VK_ADD }, { "subtract", VK_SUBTRACT }, { "multiply", VK_MULTIPLY }, { "divide", VK_DIVIDE }, { "decimal", VK_DECIMAL },
      { "oemplus", VK_OEM_PLUS }, { "oemminus", VK_OEM_MINUS },
   };
   for (const std::string& part : Split(text, '+'))
   {
      const std::string p = Lower(part);
      if (p.empty() || p == "none") return false;
      if (p == "shift") mods |= MOD_SHIFT;
      else if (p == "ctrl" || p == "control") mods |= MOD_CONTROL;
      else if (p == "alt") mods |= MOD_ALT;
      else if (p == "windows" || p == "win") mods |= MOD_WIN;
      else if (vk != 0) return false; // two keys
      else if (const auto it = names.find(p); it != names.end()) vk = it->second;
      else if (p.size() == 1 && std::isalnum(static_cast<unsigned char>(p[0]))) vk = static_cast<UINT>(std::toupper(static_cast<unsigned char>(p[0])));
      else if (p[0] == 'f' && p.size() <= 3 && ParseIntOr(p.substr(1), 0) >= 1 && ParseIntOr(p.substr(1), 0) <= 24) vk = VK_F1 + ParseIntOr(p.substr(1), 0) - 1;
      else if (p.starts_with("numpad") && p.size() == 7 && std::isdigit(static_cast<unsigned char>(p[6]))) vk = VK_NUMPAD0 + (p[6] - '0');
      else return false;
   }
   return vk != 0;
}

static void ShowLevel()
{
   static unsigned int handle = 0;
   static uint64_t shownAt = 0;
   static constexpr int SHOW_MS = 2000;
   if (!overlayProp_Get() || vpxApi == nullptr)
      return;
   const int bars = level / 10;
   const std::string text = muted ? "ROM volume  muted"s : "ROM volume  " + std::to_string(level) + "%  [" + std::string(bars, '|') + std::string(MaxLevel() / 10 - bars, '.') + "]" + (level == MaxLevel() ? " max" : "");
   // Update the notification still on screen, so holding a key does not stack popups
   const uint64_t now = GetTickCount64();
   handle = handle != 0 && now - shownAt < SHOW_MS - 100 ? vpxApi->UpdateNotification(handle, text.c_str(), SHOW_MS) : 0;
   if (handle == 0)
      handle = vpxApi->PushNotification(text.c_str(), SHOW_MS);
   shownAt = now;
}

static void MSGPIAPI OnHotkeyMain(void* userData)
{
   if (table.empty())
      return;
   const int id = static_cast<int>(reinterpret_cast<intptr_t>(userData));
   if (id == HK_Mute)
      SetMute(!muted);
   else
   {
      SetMute(0);
      SetLevel(static_cast<float>(level + (id == HK_Up ? settings.step : -settings.step)));
   }
   ShowLevel();
}

static std::thread hotkeyThread;

static void StartHotkeys()
{
   std::vector<std::tuple<int, UINT, UINT, std::string>> keys;
   for (const HotkeyDef& d : hotkeyDefs)
   {
      const auto it = settings.keys.find(Lower(d.name));
      const std::string text = it != settings.keys.end() ? it->second : d.def;
      UINT mods, vk;
      if (ParseHotkey(text, mods, vk))
         keys.emplace_back(d.id, mods, vk, d.name + " = "s + text);
      else if (!text.empty() && Lower(text) != "none")
         LOGW("Key "s + d.name + ": cannot read '" + text + "'");
   }
   if (keys.empty())
      return;
   hotkeyThread = std::thread([keys]()
      {
         MSG msg;
         PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // creates the message queue
         // A key can still be held by the previous VPX while it closes (SPIKE 2 games started from the
         // front end), so the ones refused are tried again every second for a minute
         auto pending = keys;
         int tries = 0;
         auto registerKeys = [&]()
         {
            std::erase_if(pending, [](const auto& k)
               {
                  const auto& [id, mods, vk, label] = k;
                  if (!RegisterHotKey(nullptr, id, mods, vk))
                     return false;
                  LOGI("Key "s + label);
                  return true;
               });
            if (++tries == 1 || tries == 60)
               for (const auto& k : pending)
                  LOGW("Key already used by another program or plugin"s + (tries == 1 ? ", trying again: " : ": ") + std::get<3>(k));
         };
         registerKeys();
         UINT_PTR timer = pending.empty() ? 0 : SetTimer(nullptr, 0, 1000, nullptr);
         while (GetMessageW(&msg, nullptr, 0, 0) > 0)
            if (msg.message == WM_TIMER && timer != 0)
            {
               registerKeys();
               if (pending.empty() || tries >= 60)
               {
                  KillTimer(nullptr, timer);
                  timer = 0;
               }
            }
            else if (msg.message == WM_HOTKEY)
               msgApi->RunOnMainThread(endpointId, 0.0, OnHotkeyMain, reinterpret_cast<void*>(static_cast<intptr_t>(msg.wParam)));
         for (const auto& k : keys)
            UnregisterHotKey(nullptr, std::get<0>(k));
      });
}

static void StopHotkeys()
{
   if (!hotkeyThread.joinable())
      return;
   const DWORD tid = GetThreadId(hotkeyThread.native_handle());
   for (int i = 0; i < 100 && !PostThreadMessageW(tid, WM_QUIT, 0, 0); i++) // it may not have its message queue yet
      Sleep(10);
   hotkeyThread.join();
}

///////////////////////////////////////////////////////////////////////////////
// Table start / end

static void EndTable()
{
   StopHotkeys();
   EndSpike2();
   if (afterSubscribed)
      msgApi->UnsubscribeMsg(onAudioUpdateId, OnAudioAfter, nullptr);
   afterSubscribed = false;
   table.clear();
   level = 100;
   muted = false;
   isRomEndpoint.clear();
}

static void MSGPIAPI OnGameStart(const unsigned int, void*, void*)
{
   EndTable();
   VPXTableInfo info {};
   if (vpxApi) vpxApi->GetTableInfo(&info);
   std::string name = TableName(info.path);
   if (name.empty()) // the VPX front end: no ROM
      return;
   StartSpike2();
   if (spike2) // the app's prepared copies end with a checksum that changes with the app: not part of the name
      name = std::regex_replace(name, std::regex("-[0-9a-f]{32}$"), "");
   LoadSettings();
   LoadLevels();
   level = settings.def;
   for (const auto& [row, v] : levels)
      if (Lower(row) == Lower(name))
         level = v;
   level = std::min(level, MaxLevel());
   table = name;
   ApplySpike2();
   msgApi->SubscribeMsg(endpointId, onAudioUpdateId, OnAudioAfter, nullptr);
   afterSubscribed = true;
   LOGI("ROM volume for '"s + table + "': " + std::to_string(level) + "%" + (spike2 ? " (SPIKE 2 app, its own volume " + std::to_string(spike2Volume) + "%)" : ""));
   StartHotkeys();
}

static void MSGPIAPI OnGameEnd(const unsigned int, void*, void*) { EndTable(); }

} // namespace ROMVolume

using namespace ROMVolume;

MSGPI_EXPORT void MSGPIAPI ROMVolumePluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
   msgApi = api;
   endpointId = sessionId;
   LPISetup(endpointId, msgApi);
   for (MsgSettingDef* prop : { &levelProp, &muteProp, &overlayProp })
      msgApi->RegisterSetting(endpointId, prop);

   const unsigned int getVpxApiId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
   msgApi->BroadcastMsg(endpointId, getVpxApiId, &vpxApi);
   msgApi->ReleaseMsgID(getVpxApiId);

   // VPX's mixer answers this. If it already exists, it is called before this plugin.
   GetAudioOutputMsg output { CTLPI_AUDIO_TARGET_BACKGLASS, 0 };
   const unsigned int getOutputId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_OUTPUT_MSG);
   msgApi->BroadcastMsg(endpointId, getOutputId, &output);
   msgApi->ReleaseMsgID(getOutputId);
   if (output.sampleRate != 0)
      LOGW("Turned on while VPX was running: restart VPX for the ROM volume to work"s);

   msgApi->SubscribeMsg(endpointId, onAudioUpdateId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG), OnAudioBefore, nullptr);
   msgApi->SubscribeMsg(endpointId, onGameStartId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_START), OnGameStart, nullptr);
   msgApi->SubscribeMsg(endpointId, onGameEndId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END), OnGameEnd, nullptr);
}

MSGPI_EXPORT void MSGPIAPI ROMVolumePluginUnload()
{
   EndTable();
   msgApi->FlushPendingCallbacks(endpointId);
   msgApi->UnsubscribeMsg(onAudioUpdateId, OnAudioBefore, nullptr);
   msgApi->UnsubscribeMsg(onGameStartId, OnGameStart, nullptr);
   msgApi->UnsubscribeMsg(onGameEndId, OnGameEnd, nullptr);
   msgApi->ReleaseMsgID(onAudioUpdateId);
   msgApi->ReleaseMsgID(onGameStartId);
   msgApi->ReleaseMsgID(onGameEndId);
   vpxApi = nullptr;
   msgApi = nullptr;
}
