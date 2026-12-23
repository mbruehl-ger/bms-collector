#!/usr/bin/env python3
"""
merge.py — Erzeugt ein Merged-Binary (Factory-Layout) für Standard ESP32 (4MB).

Layout:
  0x0000:  0xFF Padding (4KB)
  0x1000:  bootloader.bin
  0x8000:  partitions.bin
  0x10000: firmware.bin (app)

Aufruf:
  python3 merge.py
"""
import os, sys

BUILD = os.path.join(os.path.dirname(__file__), '..', '.pio', 'build', 'esp32dev')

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
out += b'\xff' * 0x1000           # 0x0000 padding (4KB)
out += pad_to(bootloader, 0x7000) # 0x1000 → 0x8000 (28KB)
out += pad_to(partitions, 0x8000) # 0x8000 → 0x10000 (32KB)
out += firmware                    # 0x10000

outpath = os.path.join(os.path.dirname(__file__), 'bms-collector-merged.bin')
with open(outpath, 'wb') as f:
    f.write(out)

print(f"OK: {outpath} ({len(out):,} bytes = {len(out)/1024:.0f} KB)")
print(f"  bootloader: {len(bootloader):,} bytes @ 0x1000")
print(f"  partitions: {len(partitions):,} bytes @ 0x8000")
print(f"  firmware:   {len(firmware):,} bytes @ 0x10000")
