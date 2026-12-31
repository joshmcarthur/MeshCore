// Simulated hikes for the track beacon, see run.sh
#include <math.h>
#include <stdio.h>
#include <functional>
#include <map>
#include <memory>
#include <regex>
#include <string>
#include <vector>
#include "helpers/track/TrackBeacon.h"

using namespace track;

static int failures = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL line %d  %s\n", __LINE__, #c); } } while (0)

static const uint32_t T0 = 1798600000;
struct Msg { uint32_t at, time; std::string text; };

struct Dev : public BeaconHost {
  std::map<std::string, std::vector<uint8_t>> files;
  std::vector<Msg> sent;
  TrackBeacon trk;
  uint32_t ms = 1000;
  bool gps = false, has_fix = true, radio_ok = true, fail_writes = false;
  ChannelState chan = ChannelState::ok;
  Feedback last_fb = Feedback::stopped;
  Fix fix = {};

  void boot() { trk.~TrackBeacon(); new (&trk) TrackBeacon(); trk.begin(*this); }
  bool readFile(const char* n, void* d, size_t len) override {
    auto it = files.find(n);
    if (it == files.end() || it->second.size() != len) return false;
    memcpy(d, it->second.data(), len); return true;
  }
  bool writeFile(const char* n, const void* s, size_t len) override {
    if (fail_writes) return false;
    files[n].assign((const uint8_t*)s, (const uint8_t*)s + len); return true;
  }
  bool removeFile(const char* n) override { return files.erase(n) > 0; }
  bool findSegments(char id, uint32_t& lo, uint32_t& hi) override {
    bool any = false;
    for (auto& f : files) {
      if (f.first.size() != 7 || f.first[0] != id) continue;
      uint32_t s = strtoul(f.first.c_str() + 1, 0, 16);
      if (!any || s < lo) lo = s;
      if (!any || s > hi) hi = s;
      any = true;
    }
    return any;
  }
  uint32_t millisNow() override { return ms; }
  bool getFix(Fix& f) override { if (!gps || !has_fix) return false; f = fix; return true; }
  void setTracking(bool on) override { gps = on; }
  ChannelState checkChannel(const char* n) override { return strcmp(n, "Trail") ? ChannelState::not_found : chan; }
  bool sendText(const char* c, uint32_t t, const char* s) override {
    if (!radio_ok || checkChannel(c) != ChannelState::ok) return false;
    sent.push_back({ms, t, s}); return true;
  }
  void onFeedback(Feedback f) override { last_fb = f; }

  std::string cmd(const char* c) {
    char r[161]; memset(r, 0x55, sizeof r); r[160] = 0;
    CHECK(trk.handleCommand(c, r)); CHECK(strlen(r) < 160); return r;
  }
  uint32_t walked = 0;
  void walk(uint32_t secs, std::function<void(uint32_t)> each = nullptr) {
    for (uint32_t s = 0; s < secs; s++) {
      ms += 1000; walked++;
      double t = walked * 1.2;
      fix.time = T0 + ms / 1000;
      fix.lat = -41150000 + (int32_t)(t * 6.5 + 900 * sin(t / 180));
      fix.lon = 175200000 + (int32_t)(t * 7.5 + 1200 * cos(t / 140));
      fix.alt = 200;
      if (each) each(s);
      trk.loop();
    }
  }
};

static bool parse(const std::string& s, double& lat, double& lon) {
  // the exact patterns used by MeshTrax and MeshCore Open
  static const std::regex trax(R"(^m:([\-0-9.]+),([\-0-9.]+)\|([^|]*)(?:\|(.*))?$)"), open(R"(m:([\-0-9.]+),([\-0-9.]+)\|([^|]*)\|(.*))");
  std::smatch a, b;
  if (!std::regex_match(s, a, trax) || !std::regex_search(s, b, open)) return false;
  CHECK(a[3] == "track" && b[3] == "track" && b[4] == "");
  lat = std::stod(a[1]); lon = std::stod(a[2]);
  return true;
}

#define DEV auto pd = std::make_unique<Dev>(); Dev& d = *pd; d.boot()

static void testRegular() {
  printf("regular sending\n");
  DEV;
  CHECK(d.cmd("trk channel Trail") == "OK");
  d.walk(600); CHECK(d.sent.empty());          // nothing until started
  d.cmd("trk start"); CHECK(d.last_fb == Feedback::started);
  d.walk(3600);
  CHECK(d.sent.size() == 12);
  for (size_t i = 1; i < d.sent.size(); i++) { CHECK(d.sent[i].at - d.sent[i - 1].at >= 300000); CHECK(d.sent[i].at - d.sent[i - 1].at <= 305000); }
  double la, lo;
  CHECK(parse(d.sent.back().text, la, lo));
  CHECK(fabs(la + 41.15) < 0.1 && fabs(lo - 175.2) < 0.1);
  d.trk.stop(); CHECK(!d.gps);
  CHECK(d.sent.size() == 14 && d.sent.back().text == "Tracking stopped");
  CHECK(parse(d.sent[12].text, la, lo)); CHECK(fabs(la - d.fix.lat / 1e6) < 1e-5 && fabs(lo - d.fix.lon / 1e6) < 1e-5);
  d.walk(3600); CHECK(d.sent.size() == 14);
  printf("  e.g. \"%s\"\n  %s\n", d.sent[12].text.c_str(), d.cmd("trk").c_str());
}

static void testFormat() {
  printf("coordinates of every sign and size\n");
  int32_t c[][2] = {{-41150120, 175200340}, {5, -5}, {-1, 1}, {-49, 51}, {89999999, -179999999}, {-500000, 9}, {0, 0}};
  for (auto& p : c) {
    DEV; d.cmd("trk channel Trail"); d.gps = true; d.fix = {T0, p[0], p[1], 0}; d.cmd("trk start"); d.ms += 1; d.trk.loop();
    double la = 99, lo = 999; CHECK(d.sent.size() == 1 && parse(d.sent[0].text, la, lo));
    CHECK(fabs(la - p[0] / 1e6) < 6e-6 && fabs(lo - p[1] / 1e6) < 6e-6);
  }
}

static void testPrivacy() {
  printf("never sends to a missing or public channel\n");
  DEV;
  d.cmd("trk start"); CHECK(d.last_fb == Feedback::started_not_sending);
  d.walk(900); CHECK(d.sent.empty()); CHECK(d.trk.headSeq() > 40);       // still records
  CHECK(d.cmd("trk channel Nope").find("Error") == 0);
  d.chan = ChannelState::not_private; CHECK(d.cmd("trk channel Trail").find("Error") == 0);
  d.chan = ChannelState::ok; d.cmd("trk channel Trail"); d.walk(60); size_t n = d.sent.size(); CHECK(n == 1);
  d.chan = ChannelState::not_private; d.walk(3600); CHECK(d.sent.size() == n);        // key swapped for a public one
  CHECK(d.cmd("trk").find("not private") != std::string::npos); CHECK(d.cmd("trk send").find("Error") == 0);
  d.chan = ChannelState::ok; d.walk(60); CHECK(d.sent.size() == n + 1);
  d.cmd("trk start quiet"); n = d.sent.size(); d.walk(3600); d.cmd("trk stop"); CHECK(d.sent.size() == n);
}

static void testCatchup() {
  printf("sending earlier positions\n");
  DEV; d.cmd("trk channel Trail"); d.cmd("trk start quiet"); d.walk(4 * 3600); CHECK(d.sent.empty());
  printf("  %s\n", d.cmd("trk send").c_str());
  uint32_t from = d.ms; d.trk.stop(); d.walk(900);
  std::vector<Msg> pos; double la, lo; for (auto& m : d.sent) if (parse(m.text, la, lo)) pos.push_back(m);
  CHECK(pos.size() >= 20);
  uint32_t prev = 0; int old = 0;
  for (auto& m : pos) if (m.time < T0 + from / 1000 - 5) { CHECK(m.time > prev); prev = m.time; old++; }   // original times, in order
  CHECK(old >= 19); CHECK(pos.back().at - pos[0].at >= 19 * 20000 - 1000);
  size_t n = d.sent.size(); d.walk(3600); CHECK(d.sent.size() == n);
  d.cmd("trk send 30"); d.walk(900);
  CHECK(d.sent.size() == n + 20); CHECK(d.sent[n].time >= T0 + from / 1000 - 1900);
  d.cmd("trk start quiet"); d.walk(3600); n = d.sent.size();
  d.cmd("trk send"); d.walk(3600); CHECK(d.sent.size() == n + 20);          // stays quiet: no live positions
  d.cmd("trk send"); d.walk(50); d.cmd("trk start quiet"); n = d.sent.size(); d.walk(900); CHECK(d.sent.size() == n);
}

static void testTrouble() {
  printf("no fix, busy radio, failing flash, crashes\n");
  DEV; d.cmd("trk channel Trail"); d.has_fix = false; d.cmd("trk start"); d.walk(1200); CHECK(d.sent.empty());
  d.has_fix = true; d.walk(10); CHECK(d.sent.size() == 1);
  d.radio_ok = false; d.walk(600); d.radio_ok = true; d.walk(40); CHECK(d.sent.size() == 2);
  d.fail_writes = true; d.walk(600); d.fail_writes = false; d.walk(200);
  for (int k = 0; k < 40; k++) {
    uint32_t head = d.trk.headSeq(); d.gps = false; d.boot();
    CHECK(d.trk.isRecording() && d.gps); CHECK(head - d.trk.headSeq() <= 12);
    d.walk(200 + k * 7);
  }
  uint32_t t = 0; int bad = 0; TrackPoint p;
  for (uint32_t s = 0; s < d.trk.headSeq(); s++) { if (!d.trk.log().get(s, p) || p.time <= t) bad++; else t = p.time; }
  CHECK(bad == 0);
  d.trk.stop(); uint32_t head = d.trk.headSeq(); d.cmd("trk clear yes"); d.boot(); CHECK(d.trk.headSeq() == head);
  CHECK(d.cmd("trk send").find("sending 0") != std::string::npos);
}

static void testFull() {
  printf("log wraps when full\n");
  DEV; TrackPoint p = {}; uint32_t total = TRACK_MAX_SEGS * TRACK_SEG_POINTS + 1000;
  for (uint32_t i = 0; i < total; i++) { p.time = i + 1; CHECK(d.trk.log().put(i, p)); }
  d.trk.log().flush(); CHECK(d.trk.log().endSeq() == total && !d.trk.log().get(0, p) && d.trk.log().get(total - 20000, p));
  CHECK((int)d.files.size() <= TRACK_MAX_SEGS + 1);
}

static void testCommands() {
  DEV; char r[161]; CHECK(!d.trk.handleCommand("trkx", r)); CHECK(!d.trk.handleCommand("reboot", r));
  for (auto c : {"trk every 5", "trk dist 1", "trk nonsense", "trk send abc", "trk channel "}) CHECK(d.cmd(c).find("Error") == 0);
  CHECK(d.cmd("trk every 600") == "OK"); d.cmd("trk channel Trail"); d.cmd("trk start"); d.walk(3600); CHECK(d.sent.size() == 6);
  CHECK(d.cmd("trk get 0").size() == 4 + 140); CHECK(d.cmd("trk get 99999999").size() < 20);
}

#ifndef NO_MAIN
int main() {
  testRegular(); testFormat(); testPrivacy(); testCatchup(); testTrouble(); testFull(); testCommands();
  printf("%d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
#endif
