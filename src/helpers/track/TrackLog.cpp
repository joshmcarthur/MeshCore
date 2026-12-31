#include "TrackLog.h"
#include <stdio.h>

namespace track {

void TrackLog::segName(char id, uint32_t seg, char* dest) {
  snprintf(dest, 16, "%c%06lx", id, (unsigned long)(seg & 0xFFFFFF));
}

void TrackLog::begin(FileStore& fs, SegCache& cache, char id) {
  _fs = &fs;
  _cache = &cache;
  _id = id;
  _any = _fs->findSegments(id, _lo_seg, _hi_seg);
}

bool TrackLog::flush() {
  if (_cache->owner != _id || !_cache->dirty) return true;
  char name[16];
  nameOf(_cache->seg, name);
  if (!_fs->writeFile(name, _cache->pts, sizeof(_cache->pts))) return false;   // stays dirty, retried later
  _cache->dirty = false;
  return true;
}

bool TrackLog::load(uint32_t seg) {
  if (_cache->owner == _id && _cache->seg == seg) return true;

  char name[16];
  if (_cache->owner && _cache->dirty) {   // may belong to another log sharing this cache
    segName(_cache->owner, _cache->seg, name);
    if (!_fs->writeFile(name, _cache->pts, sizeof(_cache->pts))) return false;
    _cache->dirty = false;
  }

  nameOf(seg, name);
  _cache->owner = _id;
  _cache->seg = seg;
  if (!_fs->readFile(name, _cache->pts, sizeof(_cache->pts))) {
    memset(_cache->pts, 0, sizeof(_cache->pts));   // new segment, or a hole
  }
  return true;
}

void TrackLog::dropOldest() {
  char name[16];
  nameOf(_lo_seg, name);
  _fs->removeFile(name);
  if (_cache->owner == _id && _cache->seg == _lo_seg) { _cache->owner = 0; _cache->dirty = false; }
  _lo_seg++;
}

bool TrackLog::put(uint32_t seq, const TrackPoint& pt) {
  uint32_t seg = seq / TRACK_SEG_POINTS;
  if (_any && seg < _lo_seg && _hi_seg - seg >= TRACK_MAX_SEGS) return false;   // older than we keep
  if (!load(seg)) return false;

  if (!_any) {
    _any = true;
    _lo_seg = _hi_seg = seg;
  } else {
    if (seg < _lo_seg) _lo_seg = seg;
    if (seg > _hi_seg) {
      if (seg - _hi_seg >= TRACK_MAX_SEGS) {     // jumped past everything held
        uint32_t hi = _hi_seg;
        while (_lo_seg <= hi) dropOldest();
        _lo_seg = seg;
        if (!load(seg)) return false;
      }
      _hi_seg = seg;
      while (_hi_seg - _lo_seg >= TRACK_MAX_SEGS) dropOldest();
    }
  }

  TrackPoint& slot = _cache->pts[seq % TRACK_SEG_POINTS];
  slot = pt;
  slot.flags |= TRACK_PT_VALID;
  slot.reserved = 0;
  _cache->dirty = true;
  return true;
}

bool TrackLog::get(uint32_t seq, TrackPoint& pt) {
  uint32_t seg = seq / TRACK_SEG_POINTS;
  if (!_any || seg < _lo_seg || seg > _hi_seg) return false;
  if (!load(seg)) return false;
  pt = _cache->pts[seq % TRACK_SEG_POINTS];
  return pt.isValid();
}

uint32_t TrackLog::endSeq() {
  if (!_any || !load(_hi_seg)) return 0;
  for (int i = TRACK_SEG_POINTS - 1; i >= 0; i--) {
    if (_cache->pts[i].isValid()) return _hi_seg * TRACK_SEG_POINTS + i + 1;
  }
  return _hi_seg * TRACK_SEG_POINTS;
}

void TrackLog::clear() {
  if (_cache->owner == _id) { _cache->owner = 0; _cache->dirty = false; }
  if (!_any) return;
  char name[16];
  for (uint32_t s = _lo_seg; s <= _hi_seg; s++) {
    nameOf(s, name);
    _fs->removeFile(name);
  }
  _any = false;
}

}
