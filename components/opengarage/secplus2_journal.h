// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "secplus2_counter.h"
#include <array>
#include <cstdint>
#include <cstring>

namespace esphome::opengarage {
// Flash supplies aligned read/program operations (sector 0 or 1, byte offset)
// and erase. Marker is a durable per-current-ID seal outside these sectors.
template<class Flash, class Marker> class Sec2Journal {
  struct Record { uint32_t id, limit, crc, commit; };
  static constexpr unsigned BYTES = 4096, SLOTS = BYTES / sizeof(Record);
  static constexpr uint32_t HEADER = 0x4f474a31, COMMIT = 0xfffffffe, EMPTY = UINT32_MAX;
  static_assert(sizeof(Record) == 16);
  struct Entry { uint32_t id, limit; };
  // Oldest first. Retain sixteen retired identities plus the active one.
  std::array<Entry,17> history_{};
  unsigned used_ = 0, sector_ = 0, tail_ = 2;
  uint32_t generation_ = 0, client_ = 0;
  Flash &flash_;
  Marker &marker_;
  bool mounted_ = false;

  static uint32_t checksum(uint32_t a, uint32_t b) {
    uint32_t crc = EMPTY;
    for (uint32_t word : {a,b}) {
      for (unsigned i = 0; i < 32; ++i) {
        const bool feedback = (crc ^ word) & 1U;
        crc >>= 1;
        if (feedback) crc ^= 0xedb88320U;
        word >>= 1;
      }
    }
    return ~crc;
  }
  static bool blank(const Record &r) { return (r.id & r.limit & r.crc & r.commit) == EMPTY; }
  static bool valid(const Record &r) { return r.commit == COMMIT && r.crc == checksum(r.id,r.limit); }
  bool get(unsigned bank, unsigned slot, Record &r) {
    return flash_.read(bank,slot*sizeof(r),&r,sizeof(r));
  }
  // The commit word is programmed only after verifying the payload.
  bool put(unsigned bank, unsigned slot, uint32_t id, uint32_t limit) {
    Record r{id,limit,checksum(id,limit),COMMIT}, check;
    unsigned at = slot*sizeof(r);
    return flash_.program(bank,at,&r,12) && get(bank,slot,check) &&
           !std::memcmp(&check,&r,12) && check.commit == EMPTY &&
           flash_.program(bank,at+12,&r.commit,4) && get(bank,slot,check) &&
           !std::memcmp(&check,&r,sizeof(r));
  }
  int index(uint32_t id) const {
    for (unsigned i=0;i<used_;++i) if (history_[i].id==id) return i;
    return -1;
  }
  bool remember(uint32_t id,uint32_t limit) {
    int pos=index(id);
    if (pos>=0 && limit<history_[pos].limit) return false;
    if (pos<0 && used_<history_.size()) pos=used_++;
    if (pos<0) pos=0;
    for (unsigned i=pos;i+1<used_;++i) history_[i]=history_[i+1];
    history_[used_-1]={id,limit};
    return true;
  }
  bool read_back() {
    for (unsigned i=2;i<SLOTS;++i) {
      Record r;
      if (!get(sector_,i,r)) return false;
      if (blank(r)) continue;
      tail_=i+1; // Never overwrite a partly programmed slot.
      if (r.commit == EMPTY) {
        // A fully written payload might have lost its commit bit. Burn this
        // reservation conservatively. A torn payload never authorized a send.
        if (r.crc != checksum(r.id, r.limit)) continue;
      } else if (r.commit != COMMIT || !valid(r)) {
        return false;
      }
      if (!r.id || r.limit>og_counter::end || r.limit%og_counter::batch ||
          !remember(r.id,r.limit)) return false;
    }
    return true;
  }
  bool retire(unsigned bank) {
    uint32_t zero=0,check=EMPTY;
    return flash_.program(bank,sizeof(Record),&zero,4) &&
           flash_.read(bank,sizeof(Record),&check,4) && check==0;
  }
  bool compact() {
    unsigned dest=sector_^1;
    if (!flash_.erase(dest)) return false;
    for (unsigned i=0;i<used_;++i)
      if (!put(dest,i+2,history_[i].id,history_[i].limit)) return false;
    if (!put(dest,0,HEADER,generation_+1) || !retire(sector_)) return false;
    sector_=dest; ++generation_; tail_=2+used_;
    return true;
  }
 public:
  Sec2Journal(Flash &flash, Marker &marker):flash_(flash),marker_(marker) {}
  bool mount(uint32_t id) {
    mounted_=false; used_=0; tail_=2; client_=id;
    if (!id) return false;
    Record h[2], retired[2];
    bool live[2];
    for (unsigned b=0;b<2;++b) {
      if (!get(b,0,h[b]) || !get(b,1,retired[b])) return false;
      live[b]=valid(h[b]) && h[b].id==HEADER && blank(retired[b]);
    }
    if (!live[0] && !live[1]) {
      // A fresh sector may contain the incomplete prefix of our first header.
      // Never erase foreign data or reinitialize a sealed identity.
      if (marker_.read(id)!=og_counter::Read::Missing) return false;
      Record first{HEADER,1,checksum(HEADER,1),COMMIT};
      for (unsigned b=0;b<2;++b) for (unsigned i=0;i<SLOTS;++i) {
        Record r;
        if (!get(b,i,r)) return false;
        if (blank(r)) continue;
        if (b || i || (r.id & first.id)!=first.id || (r.limit & first.limit)!=first.limit ||
            (r.crc & first.crc)!=first.crc || (r.commit & COMMIT)!=COMMIT) return false;
      }
      if (!blank(h[0]) && !flash_.erase(0)) return false;
      sector_=0; generation_=1;
      if (!put(0,0,HEADER,1)) return false;
    } else {
      sector_=live[0]?0:1;
      if (live[0] && live[1]) {
        if (h[1].limit==h[0].limit+1U) sector_=1;
        else if (h[0].limit!=h[1].limit+1U) return false;
      }
      generation_=h[sector_].limit;
      if (!read_back()) return false;
      if (live[0] && live[1] && !retire(sector_^1)) return false;
    }
    mounted_=true;
    return true;
  }
  bool known(uint32_t id) const { return index(id)>=0; }
  og_counter::Read marker() { return mounted_?marker_.read(client_):og_counter::Read::Invalid; }
  bool seal() { return mounted_ && marker_.seal(client_); }
  og_counter::Read read(unsigned slot,uint32_t &bound) const {
    if (!mounted_) return og_counter::Read::Invalid;
    int pos=index(client_);
    if (pos<0) return og_counter::Read::Missing;
    bound=history_[pos].limit;
    // A verified high-water mark implies its predecessor. Present that pair
    // to the stock allocator, including after compaction.
    if ((bound/og_counter::batch)%2!=slot) {
      if (!bound) return og_counter::Read::Missing;
      bound-=og_counter::batch;
    }
    return og_counter::Read::Valid;
  }
  bool write(unsigned slot,uint32_t limit) {
    if (!mounted_ || limit>og_counter::end || limit%og_counter::batch ||
        slot!=(limit/og_counter::batch)%2) return false;
    int pos=index(client_);
    if (pos<0 ? limit!=0 : limit!=history_[pos].limit+og_counter::batch) return false;
    if (tail_==SLOTS && !compact()) return false;
    if (!put(sector_,tail_,client_,limit)) return false;
    ++tail_;
    return remember(client_,limit);
  }
};
}  // namespace esphome::opengarage
