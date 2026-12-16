# Siliscope

## ⬇️ Install version 0.1.0

```bash
git clone <this repository> siliscope && cd siliscope
bin/build && cmake --install build --prefix ~/.local
```

A live monitor for Apple Silicon machines running Linux, following the Omarchy theme and language.

![Siliscope](screenshot.png)

## What it shows

| Panel | Figures |
| --- | --- |
| CPU | Total and per-core load, each cluster's clock and hottest sensor, load average |
| Unified memory | RAM split between the CPU side, GPU buffers, reclaimable cache and free; memory pressure |
| GPU | Load, requested clock, performance state, power, temperature, memory held and its limits |
| Power | Whole system, charger input, heatpipe, 3.8 V rail, GPU, battery flow, health, cycles |
| Swap | Each swap device, zram compression, swap-in and swap-out rates |
| Heat and Neural Engine | Temperatures, fans, Neural Engine busy time and jobs |
| Processes | CPU, RAM, GPU time and GPU memory |

## Keys

| Key | Action |
| --- | --- |
| Space | Pause or resume |
| + / − | Sample faster or slower (0.5 to 5 s) |
| C, M, G, V | Sort processes by CPU, RAM, GPU, GPU memory |
| ↑ / ↓ | Scroll |
| ? | Show the shortcuts |
| Q | Quit |

## Where the figures come from, and their limits

Everything is read from `/proc` and `/sys` without root. The sensors are those of the Asahi-family drivers (`macsmc_hwmon`, the Apple GPU driver's `agx_stats` and `gpu_memory`, and `ane_stats`).

- There is no separate CPU power figure: Linux does not report one on this hardware.
- GPU load and the requested clock are what the GPU driver reports, not a measurement of its own.
- GPU use per process is shown only for your own processes.
- Tested on a MacBook Pro 16" (M1 Max). Other Apple Silicon machines should work, with any figure they lack shown as —.
