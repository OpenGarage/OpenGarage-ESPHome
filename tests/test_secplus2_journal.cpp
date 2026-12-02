// Host simulation of torn programs and partial sector erases.
#include "secplus2_journal.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

struct PowerCut {};
struct Flash {
  using Sector = std::array<uint8_t,4096>;
  std::array<Sector,2> data;
  int budget = -1;
  Flash() { for (auto &bank : data) bank.fill(255); }
  void step() { if (budget == 0) throw PowerCut{}; if (budget > 0) --budget; }
  bool read(unsigned bank,unsigned off,void *out,unsigned n) {
    assert(bank < 2 && off+n <= 4096);
    std::memcpy(out,data[bank].data()+off,n); return true;
  }
  bool program(unsigned bank,unsigned off,const void *in,unsigned n) {
    auto bytes=static_cast<const uint8_t*>(in);
    for (unsigned i=0;i<n;++i) {
      step(); auto &dst=data.at(bank).at(off+i);
      assert((dst & bytes[i]) == bytes[i]); dst &= bytes[i];
    }
    return true;
  }
  bool erase(unsigned bank) {
    for (unsigned off=0;off<4096;off+=128) {
      step(); std::fill_n(data.at(bank).begin()+off,128,255);
    }
    return true;
  }
};
struct Marker {
  uint32_t id=0;
  og_counter::Read read(uint32_t key) const {
    return key==id ? og_counter::Read::Valid : og_counter::Read::Missing;
  }
  bool seal(uint32_t key) { id=key; return true; }
};
using Journal=esphome::opengarage::Sec2Journal<Flash,Marker>;
constexpr uint32_t A=0x12342908,B=0x22442908;
uint32_t boot(Flash &flash,Marker &marker,uint32_t id) {
  Journal journal(flash,marker);
  assert(journal.mount(id));
  og_counter::Counter counter;
  counter.service(journal);
  uint32_t first;
  assert(counter.take(first));
  return first;
}
// Cut before each persistent mutation, reboot, and require a usable lease
// beyond every code which might already have gone out before the operation.
void exercise_cuts(const Flash &base, Marker marker,uint32_t floor) {
  for (int cut=0;cut<1000;++cut) {
    Flash flash=base;
    auto durable=marker;
    flash.budget=cut;
    bool finished=false;
    uint32_t minimum=floor;
    try {
      uint32_t issued=boot(flash,durable,A);
      assert(issued>=floor);
      minimum=issued+1; finished=true;
    } catch (PowerCut &) {}
    flash.budget=-1;
    assert(boot(flash,durable,A)>=minimum);
    if (finished) return;
  }
  assert(false);
}
int main() {
  Flash flash; Marker marker;
  exercise_cuts(flash,marker,0);
  assert(boot(flash,marker,A)==0);
  exercise_cuts(flash,marker,16);
  assert(boot(flash,marker,B)==0);
  unsigned floor=16;
  // Four initial records plus 250 further reservations fill bank zero.
  for (unsigned i=0;i<250;++i) {
    assert(boot(flash,marker,A)==floor); floor+=16;
  }
  exercise_cuts(flash,marker,floor);
  // Fill bank one, then cut during reuse of a previously programmed bank.
  for (unsigned i=0;i<252;++i) {
    assert(boot(flash,marker,A)==floor); floor+=16;
  }
  exercise_cuts(flash,marker,floor);
  assert(boot(flash,marker,B)==16);

  Flash corrupt; Marker sealed;
  boot(corrupt,sealed,A);
  corrupt.data[0][3*16+8]^=1; // verified payload with damaged CRC
  Journal damaged(corrupt,sealed);
  assert(!damaged.mount(A));
  Flash erased;
  Journal lost(erased,sealed);
  assert(!lost.mount(A));
  Flash history; Marker sequence;
  for (unsigned id=1;id<=18;++id) assert(boot(history,sequence,id)==0);
  Journal view(history,sequence);
  assert(view.mount(18) && !view.known(1));
  for (unsigned id=2;id<=18;++id) assert(view.known(id));
  assert(boot(history,sequence,2)==16);
  std::puts("PASS: initial reservation, append, both rollover directions, corruption and identity retention");
}
