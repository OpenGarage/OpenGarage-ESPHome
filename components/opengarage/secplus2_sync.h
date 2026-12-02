// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "esphome/core/defines.h"
#ifdef USE_OPENGARAGE_SECPLUS2_SYNC
#include "secplus2_rx.h"
#ifdef USE_OPENGARAGE_UNIFIED
#include "secplus2_counter.h"
#endif

namespace esphome::opengarage {

// Lab query session. Actuation encoders exist only with the separate control
// opt-in; the query-only image cannot encode door/light/lock/learn commands.
// A received response after a query is evidence of observed traffic, NOT an
// authenticated acknowledgement that this client's rolling sequence was accepted.
class Secplus2QuerySession {
 public:
  enum class State { STOPPED, SEEKING, OBSERVED, TIMED_OUT, WRITE_FAILED };
  static constexpr uint32_t ROLLING_MASK = 0x0FFFFFFF;
  static constexpr uint16_t GET_STATUS = 0x080, GET_OPENINGS = 0x48B;
  static constexpr uint32_t SEEK_MS = 30000, FIRST_RETRY_MS = 30000, MAX_RETRY_MS = 300000;
  void start(uint32_t client, uint32_t now) {
    if (state_ != State::STOPPED || !client) return;
    client_ = client;
    next_retry_ms_ = FIRST_RETRY_MS;
    begin_seeking_(now);
  }
  void tick(uint32_t now, const Secplus2Receiver &rx) {
    // Timeout is a paced wait, not a latched fault. Incoming frames never bypass
    // this delay. Each retry needs new observations after its own query writes.
    if (state_ == State::TIMED_OUT) {
      if (uint32_t(now - retry_started_ms_) >= retry_wait_ms_) begin_seeking_(now);
      return;
    }
    if (state_ != State::SEEKING && state_ != State::OBSERVED) return;
    if (status_sent_ && rx.valid() && rx.stats().status_frames != status_baseline_) status_seen_ = true;
    if (openings_sent_ && rx.openings().has_value() && rx.openings_frames() != openings_baseline_) openings_seen_ = true;
    if (state_ == State::OBSERVED && !rx.status_link_fresh()) {
      begin_seeking_(now);
    }
    if (status_seen_ && openings_seen_ && rx.valid()) {
      state_ = State::OBSERVED;
      next_retry_ms_ = FIRST_RETRY_MS;
    } else if (state_ == State::SEEKING && uint32_t(now - started_ms_) >= SEEK_MS) {
      state_ = State::TIMED_OUT;
      retry_started_ms_ = now;
      retry_wait_ms_ = next_retry_ms_;
      next_retry_ms_ = std::min(next_retry_ms_ * 2, MAX_RETRY_MS);
    }
  }
  std::optional<uint16_t> due(uint32_t now) const {
    if (state_ != State::SEEKING && state_ != State::OBSERVED) return {};
    const uint32_t gap = state_ == State::OBSERVED ? 5000 : 500;
    if (uint32_t(now - last_attempt_ms_) < gap) return {};
    return state_ == State::OBSERVED || !next_openings_ ? GET_STATUS : GET_OPENINGS;
  }
  bool encode_query(uint16_t command, uint8_t *packet) const {
    if (!client_ || !has_codes(1) || (command != GET_STATUS && command != GET_OPENINGS)) return false;
    const uint64_t fixed = uint64_t(client_) | (uint64_t(command & 0xF00U) << 24);
    return encode_wireline(rolling(), fixed, command & 0xFFU, packet) == 0;
  }
  void sent(uint16_t command, uint32_t now, bool ok, const Secplus2Receiver &rx) {
    last_attempt_ms_ = now;
    // Consume even a partial write. Never reuse a possibly transmitted code.
    consume_code_();
    if (!ok) { state_ = State::WRITE_FAILED; return; }
    if (command == GET_STATUS && !status_sent_) {
      status_sent_ = true; status_baseline_ = rx.stats().status_frames;
    }
    if (command == GET_OPENINGS && !openings_sent_) {
      openings_sent_ = true; openings_baseline_ = rx.openings_frames();
    }
    next_openings_ = !next_openings_;
  }
  void defer(uint32_t now) { last_attempt_ms_ = now; } // No catch-up or per-loop contention storm.
#ifdef USE_OPENGARAGE_SECPLUS2_CONTROL
  // Only the control opt-in can encode actuations. No raw command,
  // Stop or learn entrypoint. Cleanup may encode a release after a failed
  // press write, but the transport forbids starting a new action in that state.
  bool encode_door(bool open, bool pressed, uint8_t *packet) const {
    return encode_control_(0x280, (uint32_t(open) << 8) | 0x01000000U |
                                    (uint32_t(pressed) << 16), packet);
  }
  bool encode_toggle(bool pressed, uint8_t *packet) const {
    // Canonical Security+ 2.0 door action 2: one wall-button-style Toggle.
    return encode_control_(0x280, 0x01000200U | (uint32_t(pressed) << 16), packet);
  }
  bool encode_light(bool on, uint8_t *packet) const {
    return encode_control_(0x281, uint32_t(on) << 8, packet);
  }
  bool encode_lock(bool locked, uint8_t *packet) const {
    return encode_control_(0x18C, uint32_t(locked) << 8, packet);
  }
  void control_sent(uint32_t now, bool ok) {
    last_attempt_ms_ = now;
    consume_code_();
    if (!ok) state_ = State::WRITE_FAILED;
  }
#endif
  void stop() { state_ = State::STOPPED; }
  State state() const { return state_; }
  #ifdef USE_OPENGARAGE_UNIFIED
  og_counter::Counter counter;
  uint32_t rolling() const { return counter.next; }
  bool has_codes(unsigned count) const { return !counter.fault && counter.limit - counter.next >= count; }
#else
  uint32_t rolling() const { return rolling_; }
  bool has_codes(unsigned) const { return true; }
#endif
  uint32_t client() const { return client_; }
  const char *state_name() const {
#ifdef USE_OPENGARAGE_UNIFIED
    if (counter.fault) return "Rolling-code storage fault";
#endif
    switch (state_) {
      case State::SEEKING: return "Querying status/openings";
      case State::OBSERVED: return "Responses observed (not TX acknowledgement)";
      case State::TIMED_OUT: return "No response; waiting to retry";
      case State::WRITE_FAILED: return "TX failed; reboot required";
      default: return "Queries stopped";
    }
  }
 protected:
  void begin_seeking_(uint32_t now) {
    state_ = State::SEEKING;
    started_ms_ = last_attempt_ms_ = now;
    status_seen_ = openings_seen_ = status_sent_ = openings_sent_ = false;
    status_baseline_ = openings_baseline_ = 0;
    next_openings_ = false;
    // Deliberately preserve client_, rolling_, and the current backoff.
  }
#ifdef USE_OPENGARAGE_SECPLUS2_CONTROL
  bool encode_control_(uint16_t command, uint32_t payload, uint8_t *packet) const {
    if (!client_ || !has_codes(1)) return false;
    return encode_wireline(rolling(), uint64_t(client_) | (uint64_t(command & 0xF00U) << 24),
                           payload | (command & 0xFFU), packet) == 0;
  }
#endif
  State state_{State::STOPPED};
  void consume_code_() {
#ifdef USE_OPENGARAGE_UNIFIED
    uint32_t used;
    counter.take(used);
#else
    rolling_ = (rolling_ + 1) & ROLLING_MASK;
#endif
  }
#ifndef USE_OPENGARAGE_UNIFIED
  uint32_t rolling_{0};
#endif
  uint32_t client_{0}, started_ms_{0}, last_attempt_ms_{0};
  uint32_t status_baseline_{0}, openings_baseline_{0};
  uint32_t retry_started_ms_{0}, retry_wait_ms_{0}, next_retry_ms_{FIRST_RETRY_MS};
  bool next_openings_{false}, status_sent_{false}, openings_sent_{false};
  bool status_seen_{false}, openings_seen_{false};
};

} // namespace esphome::opengarage
#endif
