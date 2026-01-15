
#include "parser.h"
#include <cstdio>

namespace mdp {

static inline uint32_t read_u32_unaligned(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

void StreamParser::compact_if_needed() {
  if (head_ == 0) return;
  if (head_ < (BUF_CAP / 2)) return;
  const size_t n = available();
  if (n > 0) std::memmove(buf_.data(), buf_.data() + head_, n);
  head_ = 0;
  tail_ = n;
}

void StreamParser::feed(const uint8_t* data, size_t len) {
  while (len > 0) {
    compact_if_needed();
    const size_t space = BUF_CAP - tail_;
    if (space == 0) {
      // buffer full -> drop everything (malicious/too slow). In real systems you'd resync.
      head_ = tail_ = 0;
      malformed_err_++;
    }
    const size_t ncopy = (len < space) ? len : space;
    std::memcpy(buf_.data() + tail_, data, ncopy);
    tail_ += ncopy;
    data += ncopy;
    len -= ncopy;

    while (try_parse_one()) { /* parse all */ }
  }
}

bool StreamParser::try_parse_one() {
  if (available() < HEADER_SIZE) return false;

  // Peek header (unaligned safe via memcpy)
  MsgHeader hdr;
  std::memcpy(&hdr, buf_.data() + head_, HEADER_SIZE);

  const size_t msz = msg_size_from_type(hdr.type);
  if (msz == 0) {
    // Unknown type: treat as malformed; drop 1 byte to attempt resync
    head_ += 1;
    malformed_err_++;
    return true;
  }
  if (available() < msz) return false;

  const uint8_t* msg = buf_.data() + head_;
  const size_t without_ck = msz - CHECKSUM_SIZE;
  const uint32_t want = xor_checksum(msg, without_ck);
  const uint32_t got = read_u32_unaligned(msg + without_ck);
  if (want != got) {
    checksum_err_++;
    // Resync strategy: drop 1 byte and keep scanning
    head_ += 1;
    return true;
  }

  // Sequence gap detection
  if (!have_seq_) {
    have_seq_ = true;
    last_seq_ = hdr.seq;
  } else {
    const uint32_t expected = last_seq_ + 1;
    if (hdr.seq != expected) {
      if (hdr.seq > expected) seq_gaps_ += (hdr.seq - expected);
      else seq_gaps_ += 1; // unexpected rollback
    }
    last_seq_ = hdr.seq;
  }

  ParsedMsg out;
  out.hdr = hdr;

  if (static_cast<MsgType>(hdr.type) == MsgType::Trade) {
    std::memcpy(&out.trade, msg + HEADER_SIZE, sizeof(TradePayload));
  } else if (static_cast<MsgType>(hdr.type) == MsgType::Quote) {
    std::memcpy(&out.quote, msg + HEADER_SIZE, sizeof(QuotePayload));
  }

  cb_(out);
  head_ += msz;
  return true;
}

} // namespace mdp
