#ifdef TRACK_BEACON

#include "TrackHost.h"
#include "MyMesh.h"

#define TRK_DIR   "/trk"
#define TRK_TMP   "/trk/tmp"

static void pathOf(const char* name, char* dest) {
  snprintf(dest, 24, TRK_DIR "/%s", name);
}

void TrackHost::begin(MyMesh& mesh, FILESYSTEM* fs) {
  _mesh = &mesh;
  _fs = fs;
  if (!_fs->exists(TRK_DIR)) _fs->mkdir(TRK_DIR);
}

bool TrackHost::readFile(const char* name, void* dest, size_t len) {
  char path[24];
  pathOf(name, path);
  File f = _fs->open(path, FILE_O_READ);
  if (!f) return false;
  bool ok = f.size() == len && f.read((uint8_t*)dest, len) == (int)len;
  f.close();
  return ok;
}

bool TrackHost::writeFile(const char* name, const void* src, size_t len) {
  char path[24];
  pathOf(name, path);
  _fs->remove(TRK_TMP);
  File f = _fs->open(TRK_TMP, FILE_O_WRITE);
  if (!f) {
    _fs->mkdir(TRK_DIR);      // filesystem may have been re-formatted
    return false;
  }
  bool ok = f.write((const uint8_t*)src, len) == len;
  f.close();
  return ok && _fs->rename(TRK_TMP, path);    // littlefs replaces the old file in one step
}

bool TrackHost::removeFile(const char* name) {
  char path[24];
  pathOf(name, path);
  return _fs->remove(path);
}

bool TrackHost::findSegments(char log_id, uint32_t& lowest, uint32_t& highest) {
  bool any = false;
  File dir = _fs->open(TRK_DIR, FILE_O_READ);
  if (!dir) return false;
  File f = dir.openNextFile();
  while (f) {
    const char* name = f.name();
    if (name[0] == log_id && strlen(name) == 7) {
      uint32_t seg = strtoul(&name[1], NULL, 16);
      if (!any || seg < lowest) lowest = seg;
      if (!any || seg > highest) highest = seg;
      any = true;
    }
    f.close();
    f = dir.openNextFile();
  }
  dir.close();
  return any;
}

bool TrackHost::getFix(track::Fix& fix) {
  LocationProvider* gps = sensors.getLocationProvider();
  if (!gps || !gps->isGpsOn()) return false;
  const LocationProvider::LastFix f = gps->getLastFix();
  if (!f.valid || millis() - f.acquiredAt > 10000) return false;
  if (f.fixMode == 2 || f.satellites < 4) return false;     // 2D fixes wander too much for a track
  fix.time = f.timestamp;
  fix.lat = f.latitude;
  fix.lon = f.longitude;
  fix.alt = f.altitude / 1000;
  return f.timestamp > 1767225600L;
}

void TrackHost::setTracking(bool on) {
  LocationProvider* gps = sensors.getLocationProvider();
  if (!gps) return;
  if (on) {
    gps->setGpsPeriod(0);                 // continuous while recording, whatever the normal setting is
    if (!gps->isGpsOn()) gps->setGpsOn(true);
    NodePrefs* prefs = _mesh->getNodePrefs();
    if (prefs->advert_loc_policy != ADVERT_LOC_NONE) {   // adverts are public, that would defeat the point
      prefs->advert_loc_policy = ADVERT_LOC_NONE;
      _mesh->savePrefs();
    }
  } else {
    _mesh->applyGpsPrefs();               // back to the normal setting
  }
}

track::ChannelState TrackHost::findChannel(const char* name, mesh::GroupChannel& dest) {
  // Keys that anyone has or can work out: Public, and "#name" channels
  static const uint8_t public_key[16] = { 0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a,
                                          0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72 };
  ChannelDetails ch;
  for (int i = 0; *name && _mesh->getChannel(i, ch); i++) {
    ch.name[sizeof(ch.name) - 1] = 0;
    if (strcasecmp(ch.name, name) != 0) continue;

    static const uint8_t none[32] = { 0 };
    if (memcmp(ch.channel.secret, none, 32) == 0) return track::ChannelState::not_found;
    char tag[sizeof(ch.name) + 1];
    snprintf(tag, sizeof(tag), "%s%s", ch.name[0] == '#' ? "" : "#", ch.name);
    for (char* c = tag; *c; c++) *c = tolower(*c);
    uint8_t guess[16];
    mesh::Utils::sha256(guess, sizeof(guess), (const uint8_t*)tag, strlen(tag));
    if (ch.name[0] == '#' || memcmp(ch.channel.secret, public_key, 16) == 0 ||
        memcmp(ch.channel.secret, guess, 16) == 0) return track::ChannelState::not_private;
    dest = ch.channel;
    return track::ChannelState::ok;
  }
  return track::ChannelState::not_found;
}

track::ChannelState TrackHost::checkChannel(const char* name) {
  mesh::GroupChannel ch;
  return findChannel(name, ch);
}

bool TrackHost::sendText(const char* channel, uint32_t time, const char* text) {
  mesh::GroupChannel ch;    // looked up every time, as the app may have changed it
  if (findChannel(channel, ch) != track::ChannelState::ok) return false;
  return _mesh->sendGroupMessage(time, ch, _mesh->getNodePrefs()->node_name, text, strlen(text));
}

void TrackHost::onFeedback(track::Feedback f) { _mesh->trackerFeedback((int)f); }

#endif
