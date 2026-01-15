#!/usr/bin/env bash
set -euo pipefail
./build/feed_handler --host 127.0.0.1 --port 9876 --symbols 500
