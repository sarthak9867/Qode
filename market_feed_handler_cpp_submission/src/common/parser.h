
#pragma once
#include <cstdint>
#include <cstddef>
#include <functional>
#include <array>
#include <cstring>
#include "protocol.h"

namespace mdp {

struct ParsedMsg {
  MsgHeader hdr{};
  TradePayload trade{};
  QuotePayload quote{};
};

class StreamParser {
public:
  using Callback = std::function<void(const ParsedMsg&)>;

  explicit StreamParser(Callback cb) : cb_(std::move(cb)) {}

  // Feed bytes from recv(); no allocations.
  void feed(const uint8_t* data, size_t len);

  uint64_t checksum_errors() const { return checksum_err_; }
  uint64_t malformed_errors() const { return malformed_err_; }
  uint64_t seq_gaps() const { return seq_gaps_; }
  uint32_t last_seq() const { return last_seq_; }

private:
  Callback cb_;
  static constexpr size_t BUF_CAP = 1 << 20; // 1 MiB staging buffer
  std::array<uint8_t, BUF_CAP> buf_{};
  size_t head_ = 0;
  size_t tail_ = 0;

  uint64_t checksum_err_ = 0;
  uint64_t malformed_err_ = 0;
  uint64_t seq_gaps_ = 0;
  uint32_t last_seq_ = 0;
  bool have_seq_ = false;

  size_t available() const { return tail_ - head_; }
  void compact_if_needed();
  bool try_parse_one();
};

} // namespace mdp
