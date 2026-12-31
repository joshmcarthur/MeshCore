#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace track {

// Point flags
#define TRACK_PT_VALID      0x80   // slot holds a point (all-zero slots are gaps)
#define TRACK_PT_SEG_START  0x01   // first point after 'start': begins a new GPX segment

struct TrackPoint {
  uint32_t time;      // unix seconds
  int32_t  lat, lon;  // degrees * 1e6
  int16_t  alt;       // metres
  uint8_t  flags;     // TRACK_PT_*
  uint8_t  reserved;

  bool isValid() const { return flags & TRACK_PT_VALID; }
};
static_assert(sizeof(TrackPoint) == 16, "TrackPoint is a storage format");

/** Small-file storage. writeFile() must replace the file atomically. */
class FileStore {
public:
  virtual bool readFile(const char* name, void* dest, size_t len) = 0;   // false unless exactly 'len' bytes
  virtual bool writeFile(const char* name, const void* src, size_t len) = 0;
  virtual bool removeFile(const char* name) = 0;
  // Lowest and highest segment number present for a log; false if there are none
  virtual bool findSegments(char log_id, uint32_t& lowest, uint32_t& highest) = 0;
};

#ifndef TRACK_SEG_POINTS
  #define TRACK_SEG_POINTS   256     // 4KB per file, one flash sector
#endif
#ifndef TRACK_MAX_SEGS
  #define TRACK_MAX_SEGS      96     // per log. 24576 points, about 370km at 15m spacing
#endif

/** One segment held in RAM. The device's own log has a dedicated one; everything else shares another. */
struct SegCache {
  char     owner = 0;     // 0 = empty
  uint32_t seg = 0;
  bool     dirty = false;
  TrackPoint pts[TRACK_SEG_POINTS];
};

/**
 * Points addressed by a sequence number that only ever goes up. Points can be written in any
 * order, which is what lets history that was missed be filled in later. When full, the oldest
 * segment is dropped.
 */
class TrackLog {
  FileStore* _fs;
  SegCache* _cache;
  char _id;
  bool _any;
  uint32_t _lo_seg, _hi_seg;

  void nameOf(uint32_t seg, char* dest) const { segName(_id, seg, dest); }
  bool load(uint32_t seg);
  void dropOldest();

public:
  TrackLog() : _fs(NULL), _cache(NULL), _id(0), _any(false), _lo_seg(0), _hi_seg(0) { }

  static void segName(char id, uint32_t seg, char* dest);   // dest: 16 bytes

  void begin(FileStore& fs, SegCache& cache, char id);
  bool put(uint32_t seq, const TrackPoint& pt);
  bool get(uint32_t seq, TrackPoint& pt);
  bool has(uint32_t seq) { TrackPoint p; return get(seq, p); }
  bool flush();
  void clear();

  uint32_t firstSeq() const { return _any ? _lo_seg * TRACK_SEG_POINTS : 0; }  // lowest seq that may be held
  uint32_t endSeq();     // one past the highest point held, 0 if empty
};

}
