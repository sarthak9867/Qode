
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>
#include <cstring>

namespace mdp {

struct MarketState {
  double best_bid = 0.0;
  double best_ask = 0.0;
  uint32_t bid_quantity = 0;
  uint32_t ask_quantity = 0;
  double last_traded_price = 0.0;
  uint32_t last_traded_quantity = 0;
  uint64_t last_update_time = 0;   // ns since epoch from feed
  uint64_t update_count = 0;
  double open_price = 0.0;         // for % change display
};

struct alignas(64) SeqlockSlot {
  std::atomic<uint64_t> ver{0}; // even=stable, odd=writer in progress
  MarketState state;
  char pad[64 - (sizeof(std::atomic<uint64_t>) + sizeof(MarketState)) % 64];
};

class SymbolCache {
public:
  explicit SymbolCache(size_t n) : slots_(n) {}

  size_t size() const { return slots_.size(); }

  void update_quote(uint16_t sid, double bid, uint32_t bidq, double ask, uint32_t askq, uint64_t ts) {
    auto& s = slots_[sid];
    uint64_t v = s.ver.load(std::memory_order_relaxed);
    s.ver.store(v + 1, std::memory_order_relaxed);               // odd
    s.state.best_bid = bid;
    s.state.bid_quantity = bidq;
    s.state.best_ask = ask;
    s.state.ask_quantity = askq;
    s.state.last_update_time = ts;
    s.state.update_count++;
    if (s.state.open_price == 0.0) s.state.open_price = (bid + ask) * 0.5;
    s.ver.store(v + 2, std::memory_order_release);               // even stable
  }

  void update_trade(uint16_t sid, double px, uint32_t qty, uint64_t ts) {
    auto& s = slots_[sid];
    uint64_t v = s.ver.load(std::memory_order_relaxed);
    s.ver.store(v + 1, std::memory_order_relaxed);
    s.state.last_traded_price = px;
    s.state.last_traded_quantity = qty;
    s.state.last_update_time = ts;
    s.state.update_count++;
    if (s.state.open_price == 0.0) s.state.open_price = px;
    s.ver.store(v + 2, std::memory_order_release);
  }

  MarketState snapshot(uint16_t sid) const {
    const auto& slot = slots_[sid];
    MarketState out;
    while (true) {
      uint64_t v1 = slot.ver.load(std::memory_order_acquire);
      if (v1 & 1ULL) continue;
      std::memcpy(&out, &slot.state, sizeof(MarketState));
      uint64_t v2 = slot.ver.load(std::memory_order_acquire);
      if (v1 == v2 && !(v2 & 1ULL)) break;
    }
    return out;
  }

private:
  std::vector<SeqlockSlot> slots_;
};

} // namespace mdp
