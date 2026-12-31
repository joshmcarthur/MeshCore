#pragma once

#include "TrackLog.h"

namespace track {

struct Fix {
  uint32_t time;       // unix seconds
  int32_t  lat, lon;   // degrees * 1e6
  int32_t  alt;        // metres
};

enum class Feedback : uint8_t { started, started_not_sending, stopped };
enum class ChannelState : uint8_t { ok, not_found, not_private };

/** What the beacon needs from the device. Keeps the logic testable off-target. */
class BeaconHost : public FileStore {
public:
  virtual uint32_t millisNow() = 0;
  virtual bool getFix(Fix& fix) = 0;                 // only a current fix
  virtual void setTracking(bool on) = 0;             // GPS power etc
  virtual ChannelState checkChannel(const char* name) = 0;
  // An ordinary text message to the channel. Must re-check that it is private. time = message timestamp
  virtual bool sendText(const char* channel, uint32_t time, const char* text) = 0;
  virtual void onFeedback(Feedback f) { }
};

#define TRACK_MAX_CATCHUP   20

/**
 * Records a route and posts the current position to a private channel at regular intervals, as plain
 * text in the "m:<lat>,<lon>|<label>|<flags>" form that MeshCore apps show on the map.
 */
class TrackBeacon {
  struct Settings {
    uint32_t magic;
    char     channel[32];     // name, so its key can be changed in the app at any time
    uint8_t  recording;
    uint8_t  sending;
    uint16_t every_secs;
    uint16_t min_dist_m;
    uint16_t reserved;
    uint32_t next_seq;        // lower bound, so numbering continues after 'clear'
    uint32_t start_seq;       // first point of the latest recording
  };

  BeaconHost* _host;
  Settings _cfg;
  SegCache _cache;
  TrackLog _log;
  uint32_t _next_seq;
  TrackPoint _last_pt;
  bool _have_last, _seg_start;
  uint8_t _jump_count;
  uint32_t _last_sample, _dirty_since;
  int _dirty_count;

  uint32_t _next_send;
  uint32_t _last_sent_time;   // fix time of the last position sent

  uint32_t _catchup[TRACK_MAX_CATCHUP];   // point numbers still to send
  int _catchup_num, _catchup_pos;
  uint32_t _next_catchup;

  void saveSettings();
  void sampleGps();
  void record(const Fix& fix);
  void flush();
  bool sendPosition(uint32_t time, int32_t lat, int32_t lon);
  int  queueCatchup(uint32_t minutes);
  bool canSend() const { return _cfg.sending && _cfg.channel[0]; }

public:
  TrackBeacon() : _host(NULL) { }

  void begin(BeaconHost& host);
  void loop();
  void prepareShutdown();

  bool isRecording() const { return _host && _cfg.recording; }
  void start(bool send);
  void stop();
  void toggle() { if (_cfg.recording) stop(); else start(true); }

  // "trk ..." commands. reply: 160 bytes
  bool handleCommand(const char* command, char* reply);

  uint32_t headSeq() const { return _next_seq; }
  TrackLog& log() { return _log; }
};

float distanceMetres(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2);

}
