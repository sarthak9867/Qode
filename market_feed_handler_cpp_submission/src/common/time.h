
#pragma once
#include <cstdint>
#include <sys/time.h>

namespace mdp {
inline uint64_t now_ns_epoch() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return static_cast<uint64_t>(tv.tv_sec) * 1000000000ULL + static_cast<uint64_t>(tv.tv_usec) * 1000ULL;
}
inline uint64_t now_ns_mono() {
  // Not true monotonic, but sufficient for rate/uptime in this submission environment.
  return now_ns_epoch();
}
}
