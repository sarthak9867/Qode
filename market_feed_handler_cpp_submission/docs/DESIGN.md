
# DESIGN.md (brief)
- Server: epoll accept loop thread + generator thread
- Generator: GBM using Box-Muller, 70/30 quote/trade, configurable TPS, fault injection
- Broadcast: non-blocking send; if EAGAIN/partial -> per-client pending buffer + EPOLLOUT flush
- Client: epoll ET read loop, reconnect with exponential backoff, subscription msg 0xFF + ids
- Parser: fixed staging buffer, size-by-type, XOR checksum, resync on error by dropping 1 byte
- Cache: per-symbol seqlock (single writer, multi-reader)
