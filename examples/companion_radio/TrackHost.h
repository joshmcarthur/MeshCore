#pragma once

#ifdef TRACK_BEACON

#include <helpers/track/TrackBeacon.h>
#include "DataStore.h"

class MyMesh;

/** Connects the track beacon to flash, GPS and radio. */
class TrackHost : public track::BeaconHost {
  MyMesh* _mesh;
  FILESYSTEM* _fs;

  track::ChannelState findChannel(const char* name, mesh::GroupChannel& dest);

public:
  TrackHost() : _mesh(NULL), _fs(NULL) { }
  void begin(MyMesh& mesh, FILESYSTEM* fs);

  bool readFile(const char* name, void* dest, size_t len) override;
  bool writeFile(const char* name, const void* src, size_t len) override;
  bool removeFile(const char* name) override;
  bool findSegments(char log_id, uint32_t& lowest, uint32_t& highest) override;

  uint32_t millisNow() override { return millis(); }
  bool getFix(track::Fix& fix) override;
  void setTracking(bool on) override;
  track::ChannelState checkChannel(const char* name) override;
  bool sendText(const char* channel, uint32_t time, const char* text) override;
  void onFeedback(track::Feedback f) override;
};

#endif
