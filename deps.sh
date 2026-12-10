#!/bin/sh
set -e
cd "$(dirname "$0")"
mkdir -p third_party && cd third_party
[ -d tinyusb ] || git clone -q --depth 1 --branch 0.21.0 https://github.com/hathach/tinyusb
[ -d CMSIS_6 ] || git clone -q --depth 1 --branch v6.4.0 https://github.com/ARM-software/CMSIS_6
[ -d cmsis_device_h7 ] || git clone -q --depth 1 --branch v1.10.8 https://github.com/STMicroelectronics/cmsis_device_h7
