
#pragma once
#include <atomic>
#include <cstdint>
#include <array>

namespace mdp {

class LatencyTracker {
public:
  LatencyTracker() {
    for (auto& b : buckets_) b.store(0, std::memory_order_relaxed);
  }

  void record(uint64_t ns) {
    samples_.fetch_add(1, std::memory_order_relaxed);
    uint32_t b = 0;
    uint64_t v = ns;
    while (v >>= 1) ++b;
    if (b >= NB) b = NB - 1;
    buckets_[b].fetch_add(1, std::memory_order_relaxed);
  }

  struct Stats { uint64_t p50=0,p95=0,p99=0,p999=0,count=0; };

  Stats stats() const {
    Stats s;
    s.count = samples_.load(std::memory_order_relaxed);
    if (!s.count) return s;

    auto pct = [&](double q) {
      uint64_t target = (uint64_t)(q * (double)s.count);
      if (target == 0) target = 1;
      uint64_t cum = 0;
      for (uint32_t i=0;i<NB;++i) {
        cum += buckets_[i].load(std::memory_order_relaxed);
        if (cum >= target) return (i==0)?0ULL:(1ULL<<i);
      }
      return (1ULL<<(NB-1));
    };
    s.p50 = pct(0.50);
    s.p95 = pct(0.95);
    s.p99 = pct(0.99);
    s.p999 = pct(0.999);
    return s;
  }

private:
  static constexpr uint32_t NB = 64;
  std::atomic<uint64_t> samples_{0};
  std::array<std::atomic<uint64_t>, NB> buckets_{};
};

} // namespace mdp
