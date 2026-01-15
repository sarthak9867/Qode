
# Market Data Feed Handler (C++ / epoll)

Implements the assignment:
- Exchange Simulator (Server): GBM tick generation, epoll multi-client, flow control
- Feed Handler (Client): non-blocking epoll ET socket, zero-alloc stream parser, lock-free seqlock cache
- Optional terminal visualization + latency histogram

## Build
```bash
mkdir -p build && cd build
cmake ..
make -j
```

## Run demo (2 terminals)
Terminal 1:
```bash
./exchange_simulator --port 9876 --symbols 500 --tps 100000
```

Terminal 2:
```bash
./feed_handler --host 127.0.0.1 --port 9876 --symbols 500
```

Disable UI:
```bash
./feed_handler --host 127.0.0.1 --port 9876 --symbols 500 --no-ui
```

## Notes
- Protocol sizes: Heartbeat=20, Trade=32, Quote=44 bytes.
- Checksum: XOR of all bytes except last 4 checksum bytes.
