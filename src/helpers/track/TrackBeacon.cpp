#include "TrackBeacon.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

namespace track {

#define SETTINGS_FILE      "beacon"
#define SETTINGS_MAGIC     0x314E4354   // "TCN1"

#define SAMPLE_MILLIS      5000
#define STILL_SECS         300     // record at least this often, even when not moving
#define MAX_SPEED_MPS      40
#define FLUSH_POINTS       12
#define FLUSH_MILLIS       120000
#define CATCHUP_GAP_MILLIS 20000   // repeaters are shared, so take it slowly

static bool passed(uint32_t now, uint32_t when) { return (int32_t)(now - when) >= 0; }

float distanceMetres(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2) {
  int32_t dlon = lon2 - lon1;     // shortest way round, NZ is close to the date line
  if (dlon > 180000000) dlon -= 360000000;
  if (dlon < -180000000) dlon += 360000000;
  float x = dlon * 0.111320f * cosf((lat1 / 2 + lat2 / 2) * 1.745329e-8f);
  float y = (lat2 - lat1) * 0.111320f;
  return sqrtf(x * x + y * y);
}

void TrackBeacon::begin(BeaconHost& host) {
  _host = &host;
  if (!_host->readFile(SETTINGS_FILE, &_cfg, sizeof(_cfg)) || _cfg.magic != SETTINGS_MAGIC) {
    memset(&_cfg, 0, sizeof(_cfg));
    _cfg.magic = SETTINGS_MAGIC;
    _cfg.sending = 1;            // has no effect until a channel is chosen
    _cfg.every_secs = 300;
    _cfg.min_dist_m = 15;
  }
  _cfg.channel[sizeof(_cfg.channel) - 1] = 0;

  _cache.owner = 0;
  _log.begin(host, _cache, 's');
  _next_seq = _log.endSeq();
  if (_next_seq < _cfg.next_seq) _next_seq = _cfg.next_seq;

  _have_last = false;
  _seg_start = true;
  _jump_count = 0;
  _dirty_count = 0;
  _catchup_num = _catchup_pos = 0;
  _last_sent_time = 0;
  _last_sample = _next_send = _host->millisNow();

  if (_cfg.recording) _host->setTracking(true);   // battery swap or crash mid-hike: carry on
}

void TrackBeacon::saveSettings() {
  _cfg.next_seq = _next_seq;
  _host->writeFile(SETTINGS_FILE, &_cfg, sizeof(_cfg));
}

void TrackBeacon::flush() {
  if (_dirty_count > 0 && _log.flush()) _dirty_count = 0;
}

void TrackBeacon::prepareShutdown() {
  if (!_host) return;
  _log.flush();
  saveSettings();
}

void TrackBeacon::start(bool send) {
  _cfg.sending = send;
  if (!send) _catchup_num = _catchup_pos = 0;
  if (!_cfg.recording) {
    _cfg.recording = 1;
    _cfg.start_seq = _next_seq;
    _seg_start = true;
    _have_last = false;
    _jump_count = 0;
    _catchup_num = _catchup_pos = 0;
    _last_sample = _host->millisNow() - SAMPLE_MILLIS;
    _host->setTracking(true);
  }
  _next_send = _host->millisNow();      // the first one goes as soon as there is a fix
  saveSettings();
  bool ok = canSend() && _host->checkChannel(_cfg.channel) == ChannelState::ok;
  _host->onFeedback(ok || !send ? Feedback::started : Feedback::started_not_sending);
}

void TrackBeacon::stop() {
  if (!_cfg.recording) return;
  Fix fix;
  if (_have_last && _host->getFix(fix)) record(fix);    // the end point
  if (canSend() && _have_last) {
    if (_last_pt.time > _last_sent_time) sendPosition(_last_pt.time, _last_pt.lat, _last_pt.lon);
    _host->sendText(_cfg.channel, _last_pt.time + 1, "Tracking stopped");
  }
  _cfg.recording = 0;
  _log.flush();
  _dirty_count = 0;
  saveSettings();
  _host->setTracking(false);
  _host->onFeedback(Feedback::stopped);
}

void TrackBeacon::sampleGps() {
  Fix fix;
  if (!_host->getFix(fix)) return;
  if (!_have_last) { record(fix); return; }
  if (fix.time <= _last_pt.time) return;

  float dist = distanceMetres(_last_pt.lat, _last_pt.lon, fix.lat, fix.lon);
  uint32_t secs = fix.time - _last_pt.time;
  if (dist > 200 && dist > secs * (float)MAX_SPEED_MPS && _jump_count < 3) {
    _jump_count++;                  // a glitch, unless it stays there
    return;
  }
  _jump_count = 0;
  if (dist >= _cfg.min_dist_m || secs >= STILL_SECS) record(fix);
}

void TrackBeacon::record(const Fix& fix) {
  if (_have_last && fix.time <= _last_pt.time) return;
  TrackPoint pt;
  memset(&pt, 0, sizeof(pt));
  pt.time = fix.time;
  pt.lat = fix.lat;
  pt.lon = fix.lon;
  pt.alt = fix.alt < -500 ? -500 : (fix.alt > 9000 ? 9000 : fix.alt);
  pt.flags = TRACK_PT_VALID | (_seg_start ? TRACK_PT_SEG_START : 0);
  if (!_log.put(_next_seq, pt)) return;
  _next_seq++;
  _last_pt = pt;
  _have_last = true;
  _seg_start = false;
  if (_dirty_count++ == 0) _dirty_since = _host->millisNow();
}

// The label and flags never change: apps use them to tell that it is the same pin moving
bool TrackBeacon::sendPosition(uint32_t time, int32_t lat, int32_t lon) {
  char text[48];
  int32_t la = (lat + (lat >= 0 ? 5 : -5)) / 10, lo = (lon + (lon >= 0 ? 5 : -5)) / 10;   // 5 decimals, about 1m
  snprintf(text, sizeof(text), "m:%s%ld.%05ld,%s%ld.%05ld|track|",
           la < 0 ? "-" : "", labs((long)la) / 100000, labs((long)la) % 100000,
           lo < 0 ? "-" : "", labs((long)lo) / 100000, labs((long)lo) % 100000);
  if (!_host->sendText(_cfg.channel, time, text)) return false;
  if (time > _last_sent_time) _last_sent_time = time;
  return true;
}

// Picks points spread evenly over the latest recording, or its last few minutes
int TrackBeacon::queueCatchup(uint32_t minutes) {
  _catchup_num = _catchup_pos = 0;
  uint32_t first = _cfg.start_seq > _log.firstSeq() ? _cfg.start_seq : _log.firstSeq();
  TrackPoint pt;
  uint32_t end = _next_seq;
  while (end > first && !_log.get(end - 1, pt)) end--;
  if (end <= first) return 0;
  if (minutes) {
    uint32_t since = pt.time - minutes * 60, s = end - 1;
    while (s > first && _log.get(s - 1, pt) && pt.time >= since) s--;
    first = s;
  }
  uint32_t total = end - first;
  _catchup_num = total < TRACK_MAX_CATCHUP ? total : TRACK_MAX_CATCHUP;
  for (int i = 0; i < _catchup_num; i++) {
    _catchup[i] = _catchup_num == 1 ? first : first + (uint32_t)((uint64_t)i * (total - 1) / (_catchup_num - 1));
  }
  _next_catchup = _host->millisNow();
  return _catchup_num;
}

void TrackBeacon::loop() {
  if (!_host) return;
  uint32_t now = _host->millisNow();

  if (_cfg.recording && now - _last_sample >= SAMPLE_MILLIS) {
    _last_sample = now;
    sampleGps();

    Fix fix;       // without a fix this waits, and goes out as soon as there is one
    if (canSend() && passed(now, _next_send) && _have_last && _jump_count == 0 && _host->getFix(fix) &&
        fix.time > _last_sent_time) {
      if (sendPosition(fix.time, fix.lat, fix.lon)) _next_send = now + _cfg.every_secs * 1000UL;
      else _next_send = now + 30000;      // channel missing, or the radio is busy
    }
  }

  if (_dirty_count >= FLUSH_POINTS || (_dirty_count > 0 && now - _dirty_since >= FLUSH_MILLIS)) {
    _dirty_since = now;                   // also spaces out retries if the write fails
    flush();
  }

  if (_catchup_pos < _catchup_num && passed(now, _next_catchup)) {
    TrackPoint pt;
    _next_catchup = now + CATCHUP_GAP_MILLIS;
    if (!_log.get(_catchup[_catchup_pos], pt) || sendPosition(pt.time, pt.lat, pt.lon)) _catchup_pos++;
  }
}

static bool parseUInt(const char* s, uint32_t& v) {
  char* e;
  if (*s < '0' || *s > '9') return false;
  v = strtoul(s, &e, 10);
  return *e == 0;
}

static void toBase64(const uint8_t* src, int len, char* dest) {     // len: multiple of 3
  static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  for (int i = 0; i < len; i += 3) {
    uint32_t v = (src[i] << 16) | (src[i + 1] << 8) | src[i + 2];
    *dest++ = tbl[v >> 18]; *dest++ = tbl[(v >> 12) & 63]; *dest++ = tbl[(v >> 6) & 63]; *dest++ = tbl[v & 63];
  }
  *dest = 0;
}

bool TrackBeacon::handleCommand(const char* cmd, char* reply) {
  const size_t SZ = 160;
  if (strncmp(cmd, "trk", 3) != 0 || (cmd[3] != 0 && cmd[3] != ' ')) return false;
  if (!_host) { strcpy(reply, "Error, tracker not ready"); return true; }
  cmd += 3;
  while (*cmd == ' ') cmd++;
  uint32_t v;
  ChannelState ch = _cfg.channel[0] ? _host->checkChannel(_cfg.channel) : ChannelState::not_found;
  const char* problem = !_cfg.channel[0] ? "no channel set"
                      : ch == ChannelState::not_found ? "channel not found"
                      : ch == ChannelState::not_private ? "channel is not private" : NULL;

  if (*cmd == 0 || strcmp(cmd, "status") == 0) {
    Fix fix;
    uint32_t first = _log.firstSeq() < _next_seq ? _log.firstSeq() : _next_seq;
    snprintf(reply, SZ, "> %s, %lu pts, gps %s, sending %s%s, every %us, %um", _cfg.recording ? "RECORDING" : "stopped",
             (unsigned long)(_next_seq - first), _host->getFix(fix) ? "fix" : "no fix",
             !_cfg.sending ? "off" : (problem ? "NOTHING: " : "to "),
             !_cfg.sending ? "" : (problem ? problem : _cfg.channel), _cfg.every_secs, _cfg.min_dist_m);

  } else if (strcmp(cmd, "start") == 0) {
    start(true);
    if (problem) snprintf(reply, SZ, "OK, recording, but NOT sending: %s", problem);
    else snprintf(reply, SZ, "OK, recording and sending to %s", _cfg.channel);
  } else if (strcmp(cmd, "start quiet") == 0) {
    start(false);
    strcpy(reply, "OK, recording, not sending");
  } else if (strcmp(cmd, "stop") == 0) {
    stop();
    strcpy(reply, "OK, stopped");

  } else if (strcmp(cmd, "send") == 0 || (strncmp(cmd, "send ", 5) == 0 && parseUInt(cmd + 5, v) && v > 0 && v < 100000)) {
    if (problem) { snprintf(reply, SZ, "Error, %s", problem); return true; }
    int n = queueCatchup(cmd[4] ? v : 0);
    snprintf(reply, SZ, "OK, sending %d earlier positions, one every %ds", n, CATCHUP_GAP_MILLIS / 1000);

  } else if (strncmp(cmd, "channel ", 8) == 0) {
    const char* name = cmd + 8;
    while (*name == ' ') name++;
    ChannelState s = _host->checkChannel(name);
    if (!*name || strlen(name) >= sizeof(_cfg.channel) || s == ChannelState::not_found) {
      strcpy(reply, "Error, no such channel. Add it in the app first");
    } else if (s == ChannelState::not_private) {
      strcpy(reply, "Error, anyone can read that channel. Use a private one");
    } else {
      strcpy(_cfg.channel, name);
      _catchup_num = _catchup_pos = 0;
      _next_send = _host->millisNow();
      saveSettings();
      strcpy(reply, "OK");
    }
  } else if (strncmp(cmd, "every ", 6) == 0) {
    if (!parseUInt(cmd + 6, v) || v < 60 || v > 3600) { strcpy(reply, "Error, 60-3600 seconds"); return true; }
    _cfg.every_secs = v;
    _next_send = _host->millisNow() + v * 1000UL;
    saveSettings();
    strcpy(reply, "OK");
  } else if (strncmp(cmd, "dist ", 5) == 0) {
    if (!parseUInt(cmd + 5, v) || v < 5 || v > 500) { strcpy(reply, "Error, 5-500 metres"); return true; }
    _cfg.min_dist_m = v;
    saveSettings();
    strcpy(reply, "OK");

  } else if (strcmp(cmd, "info") == 0) {          // for export: "<first> <end>"
    snprintf(reply, SZ, "> %lu %lu", (unsigned long)_log.firstSeq(), (unsigned long)_next_seq);
  } else if (strncmp(cmd, "get ", 4) == 0 && parseUInt(cmd + 4, v)) {
    // "get <seq>" -> "> <next seq> <base64 of up to 7 points, 15 bytes each>"
    uint8_t raw[7 * 15];
    int n = 0;
    if (v < _log.firstSeq()) v = _log.firstSeq();
    while (v < _next_seq && n < (int)sizeof(raw)) {
      TrackPoint pt;
      if (_log.get(v++, pt)) { memcpy(&raw[n], &pt, 15); n += 15; }
    }
    int h = snprintf(reply, SZ, "> %lu ", (unsigned long)v);
    toBase64(raw, n, reply + h);

  } else if (strcmp(cmd, "clear yes") == 0) {
    if (_cfg.recording) { strcpy(reply, "Error, stop first"); return true; }
    _log.clear();
    _cfg.start_seq = _next_seq;
    _catchup_num = _catchup_pos = 0;
    saveSettings();
    strcpy(reply, "OK, route erased");
  } else if (strncmp(cmd, "clear", 5) == 0) {
    strcpy(reply, "Use 'trk clear yes'");
  } else {
    strcpy(reply, "Error: start [quiet], stop, send [minutes], channel <name>, every <secs>, dist <metres>, clear");
  }
  return true;
}

}
