// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace esphome::opengarage {

enum class FilterMode : uint8_t { CONSENSUS, MEDIAN };
enum class TimeoutPolicy : uint8_t { IGNORE, CAP };

class DistanceFilter {
 public:
  static constexpr uint32_t ECHO_TIMEOUT_US = 26000;
  static constexpr size_t SAMPLE_COUNT = 7;
  static constexpr size_t CONSENSUS_COUNT = 5;
  void configure(FilterMode mode, TimeoutPolicy timeout, uint16_t margin_cm, uint32_t stale_ms,
                 uint32_t hold_ms = 60000) {
    *this = DistanceFilter{};
    mode_ = mode;
    timeout_ = timeout;
    margin_cm_ = margin_cm;
    margin_us_ = std::max<uint32_t>(60, uint32_t(margin_cm) * 100000 / 1716);
    stale_ms_ = stale_ms;
    hold_ms_ = std::max(hold_ms, stale_ms);
  }

  void push(uint32_t pulse_us, uint32_t now_ms) {
    if (uint32_t(now_ms - last_sample_ms_) >= stale_ms_) count_ = cursor_ = 0;
    // Timeouts supply no confirmation evidence. Age from the last real echo
    // even when the diagnostic timeout policy inserts a capped sample.
    if (!have_echo_ || uint32_t(now_ms - last_echo_ms_) >= stale_ms_) pending_count_ = 0;
    if (confirmed_ && uint32_t(now_ms - confirmed_ms_) >= hold_ms_) confirmed_.reset();
    const bool measured = pulse_us > 0 && pulse_us <= ECHO_TIMEOUT_US;
    if (measured) {
      last_echo_ms_ = now_ms;
      have_echo_ = true;
    } else {
      ++timeout_count_;
      if (timeout_ == TimeoutPolicy::IGNORE) return;
      pulse_us = ECHO_TIMEOUT_US;
    }
    samples_[cursor_] = pulse_us;
    cursor_ = (cursor_ + 1) % SAMPLE_COUNT;
    if (count_ < SAMPLE_COUNT) ++count_;
    last_sample_ms_ = now_ms;
    if (count_ < SAMPLE_COUNT) return;

    auto sorted = samples_;
    std::sort(sorted.begin(), sorted.end());
    uint32_t filtered;
    if (mode_ == FilterMode::MEDIAN) {
      filtered = sorted[SAMPLE_COUNT / 2];
    } else {
      // The tightest five are consecutive in sorted order. Strict comparison
      // keeps the first (lower-distance) group on a tie, independent of arrival order.
      size_t best = 0;
      uint32_t span = sorted[CONSENSUS_COUNT - 1] - sorted[0];
      for (size_t start = 1; start <= SAMPLE_COUNT - CONSENSUS_COUNT; ++start) {
        const uint32_t candidate = sorted[start + CONSENSUS_COUNT - 1] - sorted[start];
        if (candidate < span) { best = start; span = candidate; }
      }
      if (span > margin_us_) { reject_(measured); return; }
      uint32_t sum = 0;
      for (size_t i = best; i < best + CONSENSUS_COUNT; ++i) sum += sorted[i];
      filtered = sum / CONSENSUS_COUNT;
    }
    const auto cm = static_cast<uint16_t>(filtered * 1716 / 100000);
    if (cm == 0 || cm > 500) { reject_(measured); return; }
    last_result_ = cm;
    accepted_ms_ = now_ms;
    if (!measured) return;
    if (!confirmed_ || !within_margin_(cm, *confirmed_)) {
      if (!pending_count_ || !within_margin_(cm, pending_cm_)) {
        pending_cm_ = cm;
        pending_count_ = 0;
      }
      // Median can follow a short ghost run two outputs longer than consensus.
      if (++pending_count_ < (mode_ == FilterMode::MEDIAN ? 8 : 6)) return;
    }
    pending_count_ = 0;
    confirmed_ = cm;
    confirmed_ms_ = now_ms;
  }

  std::optional<uint16_t> distance(uint32_t now_ms) const {
    // Even CAP cannot keep disconnected hardware looking healthy indefinitely.
    if (!last_result_ || !have_echo_ || uint32_t(now_ms - accepted_ms_) >= stale_ms_ ||
        uint32_t(now_ms - last_echo_ms_) >= stale_ms_) return std::nullopt;
    return last_result_;
  }
  // Distance for door and vehicle state: ignores ghost readings that win a window
  // and rides through short faults. distance() stays unfiltered for diagnostics.
  std::optional<uint16_t> confirmed_distance(uint32_t now_ms) const {
    if (!confirmed_ || uint32_t(now_ms - confirmed_ms_) >= hold_ms_) return std::nullopt;
    return confirmed_;
  }
  // A distance held for display during a fault cannot authorize a relay command.
  std::optional<uint16_t> control_distance(uint32_t now_ms) const {
    const auto live = distance(now_ms);
    if (!live || !confirmed_ || uint32_t(now_ms - confirmed_ms_) >= stale_ms_ ||
        *live != *confirmed_) return std::nullopt;
    return live;
  }
  // Latest rejected window in centimetres, oldest first; each window is returned once.
  bool take_rejected(std::array<uint16_t, SAMPLE_COUNT> &window) {
    if (!rejected_pending_) return false;
    rejected_pending_ = false;
    window = rejected_;
    return true;
  }
  uint32_t rejected_count() const { return rejected_count_; }
  uint32_t timeout_count() const { return timeout_count_; }
  size_t sample_count() const { return count_; }

 protected:
  void reject_(bool measured) {
    if (measured) pending_count_ = 0;
    ++rejected_count_;
    for (size_t i = 0; i < SAMPLE_COUNT; ++i)
      rejected_[i] = samples_[(cursor_ + i) % SAMPLE_COUNT] * 1716 / 100000;
    rejected_pending_ = true;
  }
  bool within_margin_(uint16_t a, uint16_t b) const { return (a > b ? a - b : b - a) <= margin_cm_; }

  std::array<uint32_t, SAMPLE_COUNT> samples_{};
  size_t cursor_{0}, count_{0};
  FilterMode mode_{FilterMode::CONSENSUS};
  TimeoutPolicy timeout_{TimeoutPolicy::IGNORE};
  uint32_t margin_us_{582}, stale_ms_{10000}, accepted_ms_{0}, last_sample_ms_{0}, last_echo_ms_{0};
  uint32_t timeout_count_{0}, rejected_count_{0}, hold_ms_{60000}, confirmed_ms_{0};
  uint16_t margin_cm_{10}, pending_cm_{0};
  uint8_t pending_count_{0};
  bool have_echo_{false}, rejected_pending_{false};
  std::array<uint16_t, SAMPLE_COUNT> rejected_{};
  std::optional<uint16_t> last_result_, confirmed_;
};

}  // namespace esphome::opengarage
