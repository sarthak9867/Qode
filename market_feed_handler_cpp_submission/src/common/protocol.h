
#pragma once
#include <cstdint>
#include <cstddef>

namespace mdp {

#pragma pack(push, 1)
enum class MsgType : uint16_t { Trade = 0x01, Quote = 0x02, Heartbeat = 0x03 };

struct MsgHeader {
  uint16_t type;        // MsgType
  uint32_t seq;         // monotonically increasing
  uint64_t ts_ns;       // ns since epoch
  uint16_t symbol_id;   // 0..N-1
};
#pragma pack(pop)

constexpr size_t HEADER_SIZE = sizeof(MsgHeader);
constexpr size_t CHECKSUM_SIZE = 4;

#pragma pack(push, 1)
struct TradePayload { double price; uint32_t qty; };      // 12 bytes
struct QuotePayload { double bid; uint32_t bid_qty; double ask; uint32_t ask_qty; }; // 24 bytes
#pragma pack(pop)

constexpr size_t TRADE_SIZE = HEADER_SIZE + sizeof(TradePayload) + CHECKSUM_SIZE;   // 16+12+4=32
constexpr size_t QUOTE_SIZE = HEADER_SIZE + sizeof(QuotePayload) + CHECKSUM_SIZE;   // 16+24+4=44
constexpr size_t HEARTBEAT_SIZE = HEADER_SIZE + CHECKSUM_SIZE;                      // 16+4=20

inline uint32_t xor_checksum(const uint8_t* data, size_t len_without_checksum) {
  // XOR all bytes; return 32-bit with repeated pattern like classic XOR checksum.
  uint32_t x = 0;
  for (size_t i = 0; i < len_without_checksum; ++i) {
    x ^= static_cast<uint32_t>(data[i]);
  }
  return x;
}

inline size_t msg_size_from_type(uint16_t type) {
  switch (static_cast<MsgType>(type)) {
    case MsgType::Trade: return TRADE_SIZE;
    case MsgType::Quote: return QUOTE_SIZE;
    case MsgType::Heartbeat: return HEARTBEAT_SIZE;
    default: return 0;
  }
}

} // namespace mdp
