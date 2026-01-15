#!/usr/bin/env bash
set -euo pipefail
./build/exchange_simulator --port 9876 --symbols 500 --tps 100000
