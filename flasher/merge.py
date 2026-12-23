#!/usr/bin/env python3
"""
merge.py — Erzeugt ein Merged-Binary (Factory-Layout) für Standard ESP32 (4MB).

Layout ESP32 classic (esp32dev):
  0x0000:  0xFF Padding (4KB)
  0x1000:  bootloader.bin
  0x8000:  partitions.bin
  0x10000: firmware.bin (app)

Layout ESP32-C3 (esp32c3; bootloader starts at 0x0):
  0x0000:  bootloader.bin (padded to 0x8000)
  0x8000:  partitions.bin
  0x10000: firmware.bin (app)

Aufruf:
  python3 merge.py                 # ESP32 (esp32dev) -> bms-collector-merged.bin
  python3 merge.py esp32c3 bms-collector-c3-merged.bin
"""
import os, sys

BUILD_ENV = sys.argv[1] if len(sys.argv) > 1 else 'esp32dev'
OUT_NAME = sys.argv[2] if len(sys.argv) > 2 else 'bms-collector-merged.bin'
BUILD = os.path.join(os.path.dirname(__file__), '..', '.pio', 'build', BUILD_ENV)

def load(name):
    path = os.path.join(BUILD, name)
    with open(path, 'rb') as f:
        return f.read()

def pad_to(data, addr):
    if len(data) < addr:
        return data + b'\xff' * (addr - len(data))
    return data

bootloader = load('bootloader.bin')
partitions = load('partitions.bin')
firmware   = load('firmware.bin')

out = bytearray()
if BUILD_ENV == 'esp32dev':
    boot_addr = 0x1000
    out += b'\xff' * 0x1000           # 0x0000 padding (4KB)
    out += pad_to(bootloader, 0x7000) # 0x1000 → 0x8000 (28KB)
else:
    boot_addr = 0x0
    out += pad_to(bootloader, 0x8000) # 0x0000 → 0x8000
out += pad_to(partitions, 0x8000) # 0x8000 → 0x10000 (32KB)
out += firmware                    # 0x10000

outpath = os.path.join(os.path.dirname(__file__), OUT_NAME)
with open(outpath, 'wb') as f:
    f.write(out)

print(f"OK: {outpath} ({len(out):,} bytes = {len(out)/1024:.0f} KB)")
print(f"  bootloader: {len(bootloader):,} bytes @ 0x{boot_addr:x}")
print(f"  partitions: {len(partitions):,} bytes @ 0x8000")
print(f"  firmware:   {len(firmware):,} bytes @ 0x10000")
