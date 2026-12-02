// SPDX-License-Identifier: GPL-3.0-or-later
// Host test: built and run by test_distance_filter.py.
#include "distance_filter.h"
#include <cassert>
#include <cstdio>

using namespace esphome::opengarage;

static constexpr uint32_t REAL = 9100, GHOST = 1500, MS = 512;  // about 156 cm and 25 cm
static uint32_t now = 0;

static void ping(DistanceFilter &f, uint32_t width) {
  f.push(width, now);
  now += MS;
}
static DistanceFilter settled(FilterMode mode = FilterMode::CONSENSUS) {
  DistanceFilter f;
  f.configure(mode, TimeoutPolicy::IGNORE, 10, 10000);
  for (int i = 0; i < 15; ++i) ping(f, REAL);
  return f;
}
static bool near(std::optional<uint16_t> value, uint16_t cm) {
  return value && *value + 2 >= cm && *value <= cm + 2;
}

int main() {
  {  // Alternating ghosts are rejected and leave no echo timeout, and the state holds.
    auto f = settled();
    for (int i = 0; i < 40; ++i) ping(f, i & 1 ? GHOST : REAL);
    assert(!f.distance(now));
    assert(near(f.confirmed_distance(now), 156));
    assert(!f.control_distance(now));
    assert(f.rejected_count() > 30 && f.timeout_count() == 0);
    std::array<uint16_t, DistanceFilter::SAMPLE_COUNT> w;
    assert(f.take_rejected(w) && !f.take_rejected(w));
    int ghosts = 0;
    for (auto cm : w) ghosts += cm < 50;
    assert(ghosts == 3 || ghosts == 4);
  }
  {  // A ghost that wins a window is visible as Distance but cannot change state.
    auto f = settled();
    for (int i = 0; i < 6; ++i) ping(f, GHOST);  // two windows pass five of seven
    assert(near(f.distance(now), 26));
    assert(!f.control_distance(now));
    assert(near(f.confirmed_distance(now), 156));
    for (int i = 0; i < 7; ++i) ping(f, REAL);
    assert(near(f.confirmed_distance(now), 156));
  }
  {  // A real, lasting change is confirmed after six consecutive consensus outputs.
    auto f = settled();
    int pings = 0;
    while (!near(f.confirmed_distance(now), 43) && pings < 20) { ping(f, 2500); ++pings; }
    assert(pings == 10);
    assert(near(f.control_distance(now), 43));
  }
  {  // One outlier delays a real change without stopping it, and normal noise is tolerated.
    auto f = settled();
    for (int i = 0; i < 4; ++i) ping(f, 2500);
    ping(f, GHOST);
    for (int i = 0; i < 7; ++i) ping(f, 2500);
    assert(near(f.confirmed_distance(now), 43));
    ping(f, GHOST);
    assert(near(f.confirmed_distance(now), 43));
  }
  {  // The hold is bounded, and a ghost cannot seed state after it expires.
    auto f = settled();
    const uint32_t last = now;
    now += 59000;
    assert(!f.distance(now) && near(f.confirmed_distance(now), 156));
    now = last + 60000;
    assert(!f.confirmed_distance(now));
    for (int i = 0; i < 6; ++i) ping(f, GHOST);
    assert(!f.confirmed_distance(now));
    for (int i = 0; i < 12; ++i) ping(f, REAL);
    assert(near(f.confirmed_distance(now), 156));
  }
  for (auto mode : {FilterMode::MEDIAN, FilterMode::CONSENSUS}) {
    for (int length = 5; length <= 8; ++length) {
      auto f = settled(mode);
      bool accepted = false;
      for (int i = 0; i < length + 16; ++i) {
        ping(f, i < length ? GHOST : REAL);
        accepted |= near(f.confirmed_distance(now), 26);
      }
      assert(accepted == (length == 8));
    }
    auto f = settled(mode);
    for (int i = 0; i < 28; ++i) ping(f, i % 4 == 0 ? REAL : GHOST);
    assert(near(f.control_distance(now), 26));
    for (int width = 1500; width < 9100; width += 200) ping(f, width);
    for (int i = 0; i < 18; ++i) ping(f, REAL);
    assert(near(f.control_distance(now), 156));
    // Missing every other echo delays a real transition without losing it.
    for (int i = 0; i < 20; ++i) {
      ping(f, GHOST);
      ping(f, 0);
    }
    assert(near(f.control_distance(now), 26));
    // Count measured outputs even when separated by timeouts. Include the
    // trailing windows as the real target returns.
    for (int length = 5; length <= 8; ++length) {
      auto trial = settled(mode);
      bool accepted = false;
      for (int i = 0; i < length + 16; ++i) {
        ping(trial, i < length ? GHOST : REAL);
        ping(trial, 0);
        accepted |= near(trial.confirmed_distance(now), 26);
      }
      assert(accepted == (length == 8));
    }
    auto stale = settled(mode);
    for (int i = 0; i < 7; ++i) ping(stale, GHOST);
    for (int i = 0; i < 22; ++i) ping(stale, 0);
    for (int i = 0; i < 7; ++i) ping(stale, GHOST);
    assert(near(stale.confirmed_distance(now), 156));
  }
  std::puts("distance filter tests passed");
}
