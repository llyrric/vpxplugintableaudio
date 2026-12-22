// SPDX-License-Identifier: GPL-3.0-or-later
// Loads the real plugin dll in a small stand-in for VPX (same call order: plugins load, then the mixer
// subscribes, then the game starts) and checks what the mixer would play. Also presses the remapped keys.
// Usage: volume_test <folder holding plugin-romvolume64.dll, writable; its ini files are overwritten>
#include "VPXPlugin.h"
#include "ControllerPlugin.h"
#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <list>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

struct Cb { msgpi_msg_callback fn; void* ctx; };
static std::map<std::string, unsigned int> ids;
static std::map<unsigned int, std::list<Cb>> subs;
static std::map<std::string, MsgSettingDef*> props;
static std::mutex queueMutex;
static std::vector<std::pair<msgpi_timer_callback, void*>> queue;
static const char* endpoints[] = { "", "ROMVolume", "PinMAME", "AltSound", "VPMU", "PUP", "B2S", "WMP" };
static std::string tablePath, lastNote;
static int notes = 0, failures = 0;

static unsigned int MSGPIAPI GetMsgID(const char* ns, const char* n) { return ids.try_emplace(std::string(ns) + "." + n, static_cast<unsigned int>(ids.size() + 1)).first->second; }
static void MSGPIAPI Subscribe(const uint32_t, const unsigned int id, const msgpi_msg_callback cb, void* ctx) { subs[id].push_back({ cb, ctx }); }
static void MSGPIAPI Unsubscribe(const unsigned int id, const msgpi_msg_callback cb, void* ctx) { subs[id].remove_if([&](const Cb& c) { return c.fn == cb && c.ctx == ctx; }); }
static void MSGPIAPI Broadcast(const uint32_t, const unsigned int id, void* data) { for (const Cb& c : subs[id]) c.fn(id, c.ctx, data); }
static void MSGPIAPI Info(const uint32_t e, MsgEndpointInfo* i) { *i = {}; i->id = e < std::size(endpoints) ? endpoints[e] : nullptr; }
static void MSGPIAPI Release(const unsigned int) { }
static void MSGPIAPI Register(const uint32_t, MsgSettingDef* d)
{
   props[d->propId] = d;
   if (d->type == MSGPI_SETTING_TYPE_FLOAT) d->floatDef.Set(33.f); // a stale value saved by VPX: must be ignored
   if (d->type == MSGPI_SETTING_TYPE_BOOL) d->boolDef.Set(d->boolDef.defVal);
}
static void MSGPIAPI RunOnMain(const uint32_t, const double, const msgpi_timer_callback cb, void* u) { std::lock_guard l(queueMutex); queue.emplace_back(cb, u); }
static void MSGPIAPI Flush(const uint32_t) { std::lock_guard l(queueMutex); queue.clear(); }
static void MSGPIAPI TableInfo(VPXTableInfo* i) { i->path = tablePath.c_str(); }
static unsigned int MSGPIAPI Push(const char* m, const int) { lastNote = m; notes++; return 7; }
static unsigned int MSGPIAPI Update(const unsigned int h, const char* m, const int) { lastNote = m; return h; }

static float heard = -1.f;
static void MSGPIAPI Mixer(const unsigned int, void*, void* d) { heard = std::sqrt(static_cast<AudioUpdateMsg*>(d)->volume); } // VPX's loudness curve

static void Check(bool ok, const std::string& what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) failures++; }
static bool Near(float a, float b) { return std::abs(a - b) < 0.001f; }

static AudioUpdateMsg reused {}; // one message object per run, as a sender reusing it would
static float Play(uint32_t endpoint, float volume = 1.f)
{
   static uint8_t samples[4] = {};
   reused.sourceId.endpointId = endpoint;
   reused.volume = volume;
   reused.buffer = samples; reused.bufferSize = 4;
   heard = -1.f;
   Broadcast(endpoint, GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG), &reused);
   Check(reused.volume == volume, std::string("message restored after playing ") + endpoints[endpoint]);
   return heard;
}

static void Press(BYTE vk)
{
   const BYTE seq[] = { VK_CONTROL, VK_SHIFT, vk };
   for (BYTE k : seq) keybd_event(k, 0, 0, 0);
   for (int i = 2; i >= 0; i--) keybd_event(seq[i], 0, KEYEVENTF_KEYUP, 0);
   Sleep(150);
   std::vector<std::pair<msgpi_timer_callback, void*>> q;
   { std::lock_guard l(queueMutex); q.swap(queue); }
   for (auto& [cb, u] : q) cb(u);
}

static std::string ReadAll(const std::filesystem::path& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

int main(int argc, char** argv)
{
   if (argc < 2) return 2;
   const std::filesystem::path dir = argv[1];
   { std::ofstream f(dir / "romvolume.ini"); f << "[Settings]\nStep = 10\nSources = PinMAME, AltSound, VPMU\n[Keys]\nRomUp = Ctrl+Shift+F23\nRomDown = Shift+Ctrl+F22\nRomMute = Ctrl+Shift+F21\n"; }
   { std::ofstream f(dir / "romlevels.ini", std::ios::binary); f << "# x\nQuiet Table (Stern 2010) 1.0\t50\n"; }

   MsgPluginAPI api {};
   api.GetEndpointInfo = Info; api.GetMsgID = GetMsgID; api.SubscribeMsg = Subscribe; api.UnsubscribeMsg = Unsubscribe; api.BroadcastMsg = Broadcast;
   api.ReleaseMsgID = Release; api.RegisterSetting = Register; api.RunOnMainThread = RunOnMain; api.FlushPendingCallbacks = Flush;
   VPXPluginAPI vpx {};
   vpx.GetTableInfo = TableInfo; vpx.PushNotification = Push; vpx.UpdateNotification = Update;
   static VPXPluginAPI* vpxPtr = &vpx;
   Subscribe(0, GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API), [](const unsigned int, void*, void* d) { *static_cast<VPXPluginAPI**>(d) = vpxPtr; }, nullptr);

   const HMODULE dll = LoadLibraryW((dir / "plugin-romvolume64.dll").c_str());
   const auto load = reinterpret_cast<void(MSGPIAPI*)(uint32_t, const MsgPluginAPI*)>(GetProcAddress(dll, "ROMVolumePluginLoad"));
   const auto unload = reinterpret_cast<void(MSGPIAPI*)()>(GetProcAddress(dll, "ROMVolumePluginUnload"));
   Check(load && unload, "dll loads with the entry points VPX looks for");
   if (!load || !unload) return 1;
   load(1, &api);
   Subscribe(0, GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG), Mixer, nullptr);
   const unsigned int start = GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_START), end = GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END);
   auto& lv = props["RomVolume"]->floatDef;
   auto& mute = props["RomMute"]->boolDef;

   tablePath = ""; Broadcast(0, start, nullptr);
   Check(Near(Play(2), 1.f), "front end: nothing changed");
   Broadcast(0, end, nullptr);

   tablePath = "E:\\t\\Quiet Table (Stern 2010) 1.0.vpx"; Broadcast(0, start, nullptr);
   Check(lv.Get() == 50.f, "saved level loaded, VPX's stale value ignored");
   for (uint32_t e : { 2u, 3u, 4u }) Check(Near(Play(e), 0.5f), std::string("50% halves ") + endpoints[e]);
   for (uint32_t e : { 5u, 6u, 7u }) Check(Near(Play(e), 1.f), std::string("50% leaves alone ") + endpoints[e]);
   for (int i = 0; i < 100; i++) Broadcast(2, GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG), &reused);
   Check(Near(Play(2, 0.25f), 0.25f), "the sender's own volume still counts (0.25 -> 0.5 x 0.5)");
   AudioUpdateMsg stop {}; stop.sourceId.endpointId = 2;
   Broadcast(2, GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG), &stop);
   Check(stop.volume == 0.f, "stream stop message passes through");
   Broadcast(0, end, nullptr);
   Check(Near(Play(2), 1.f), "after the table: nothing changed");

   tablePath = "E:\\t\\Caf\xC3\xA9 v1.2.vpx"; Broadcast(0, start, nullptr);
   Check(lv.Get() == 100.f && Near(Play(2), 1.f), "new table starts at 100%");
   lv.Set(200.f); Check(Near(Play(2), 2.f), "menu: 200% doubles");
   lv.Set(0.f); Check(Play(2) == 0.f, "menu: 0% is silent");
   lv.Set(100.f); mute.Set(1); Check(Play(2) == 0.f, "menu: mute is silent");
   mute.Set(0);
   Sleep(200); // let the key thread register
   Press(VK_F23); Check(lv.Get() == 110.f, "remapped up key: +10 step  [" + lastNote + "]");
   Press(VK_F22); Press(VK_F22); Check(lv.Get() == 90.f && Near(Play(2), 0.9f), "remapped down key twice  [" + lastNote + "]");
   Check(notes == 1, "one popup, updated in place");
   Press(VK_F21); Check(Play(2) == 0.f && mute.Get(), "mute key  [" + lastNote + "]");
   Press(VK_F21); Check(Near(Play(2), 0.9f), "mute key again: back to the level");
   Press(VK_F21); Press(VK_F23); Check(Near(Play(2), 1.f) && !mute.Get(), "up while muted unmutes");
   lv.Set(80.f);
   Broadcast(0, end, nullptr);
   const std::string saved = ReadAll(dir / "romlevels.ini");
   Check(saved.find("Caf\xC3\xA9 v1.2\t80\n") != std::string::npos && saved.find("Quiet Table (Stern 2010) 1.0\t50\n") != std::string::npos, "both tables in romlevels.ini");
   Broadcast(0, start, nullptr); Check(lv.Get() == 80.f, "level comes back at the next start");

   // SPIKE 2 app session
   const std::filesystem::path app = dir / "local" / "Spike2Vpx";
   std::filesystem::create_directories(app);
   { std::ofstream f(app / "setup.json"); f << "{\"games\": [], \"volume\": 80, \"vpx_exe\": \"x\"}"; }
   SetEnvironmentVariableW(L"LOCALAPPDATA", (dir / "local").c_str());
   SetEnvironmentVariableW(L"PAD_NATIVE_SESSION", L"C:\\session");
   auto json = [&]() { return ReadAll(app / "audio.json"); };
   tablePath = "C:\\n\\beatles-007-pad-desktop-5e3e40ab73251a401eef7987088014ad.vpx";
   RegisterHotKey(nullptr, 99, MOD_CONTROL | MOD_SHIFT, VK_F23); // the previous VPX still holds the up key
   Broadcast(0, start, nullptr);
   Check(json() == "{\"gain\": 0.800, \"muted\": false}", "SPIKE 2: 100% = the app's own volume  " + json());
   lv.Set(50.f); Check(json() == "{\"gain\": 0.400, \"muted\": false}", "SPIKE 2: 50%  " + json());
   lv.Set(200.f); Check(lv.Get() == 125.f && json() == "{\"gain\": 1.000, \"muted\": false}", "SPIKE 2: stops at the app's maximum  " + json());
   mute.Set(1); Check(json() == "{\"gain\": 0.000, \"muted\": true}", "SPIKE 2: mute  " + json());
   mute.Set(0); lv.Set(60.f);
   UnregisterHotKey(nullptr, 99); Sleep(1300);
   Press(VK_F23); Check(lv.Get() == 70.f, "key taken over once the previous VPX lets go  [" + lastNote + "]");
   Broadcast(0, end, nullptr);
   Check(json() == "{\"gain\": 0.800, \"muted\": false}", "SPIKE 2: the app's volume is put back  " + json());
   tablePath = "C:\\n\\beatles-007-pad-desktop-00000000000000000000000000000000.vpx";
   Broadcast(0, start, nullptr); Check(lv.Get() == 70.f, "SPIKE 2: level kept when the app prepares the table again");
   Broadcast(0, end, nullptr);
   SetEnvironmentVariableW(L"PAD_NATIVE_SESSION", nullptr);

   // Shared settings folder, then unload during a game
   tablePath = "E:\\t\\Quiet Table (Stern 2010) 1.0.vpx";
   Broadcast(0, start, nullptr); Check(lv.Get() == 50.f, "normal table afterwards: not affected");
   unload();
   size_t left = 0; for (auto& [_, l] : subs) left += l.size();
   Check(left == 2, "unload during a game leaves nothing subscribed");
   printf("%d failure(s)\n", failures);
   return failures != 0;
}
