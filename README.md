# Siliscope

## ⬇️ Install version 0.11.1

```bash
sudo pacman -S --needed base-devel cmake git qt6-base qt6-declarative qt6-svg qt6-wayland
git clone https://github.com/RobbieUK1/siliscope && cd siliscope
bin/build && cmake --install build --prefix ~/.local
bin/install-widget   # optional: the Omarchy bar widget
```

A live monitor for Apple Silicon machines running Linux, following the Omarchy theme and language (English and Danish so far). Siliscope installs into `~/.local`; open it from the app launcher.

![Siliscope](gallery/overview.png)

![The bar widget and its graph](preview.png)

<details>
<summary>More pictures</summary>

![Processes, network, SSD and power](gallery/processes-power.png)
![Warnings and shortcuts](gallery/warnings-shortcuts.png)
![Themes and languages](gallery/themes-languages.png)

</details>

## What it shows

| Panel | Figures |
| --- | --- |
| CPU | Total load, a square for each core coloured by its own load, each cluster's clock and temperature, load average |
| Unified memory | RAM split between the CPU side, GPU buffers, reclaimable cache and free; memory pressure |
| GPU | Load, also as a share of the cores, requested clock, performance state, power, temperature, memory held and its limits |
| Power | Whole system, charger input, heatpipe, 3.8 V rail, GPU, battery flow, health, cycles |
| Swap | Each swap device, zram compression, swap-in and swap-out rates |
| Heat and Neural Engine | Temperatures, fans, Neural Engine busy time and jobs |
| Processes | CPU, RAM, GPU time and GPU memory; search by name, group by name, show up to 100. Click one for its details, and to stop or kill it |
| Network | Download and upload, Wi-Fi name, signal and link speed, totals since start-up |
| SSD | Read and write speed, operations, busy time, temperature, space on the Linux volume. Wear and health need administrator rights and are not shown |

The CPU, memory, GPU and SSD panels also list their hardware, folded away until you click "Hardware" (or press `D` for all of them): core types and caches, GPU cores, drive model and file system. Memory type and bandwidth are Apple's published figures for the chip, as the machine does not report them.

## The bar widget on its own

The widget reads its figures itself, so it also works without the app:

```bash
omarchy plugin add https://github.com/RobbieUK1/siliscope --enable
```

Use either this or `bin/install-widget`, not both. Update it with `omarchy plugin update robbie.siliscope`. "Open Siliscope" and "Settings" in its menu need the app, installed as above.

## Arranging it

The panels pack into as many columns as the window has room for, and their graphs grow into any height left over. Drag a panel by its title to move it. `Ctrl` with `+` or `−` (or the mouse wheel) makes everything bigger or smaller. All of it is remembered in `~/.config/siliscope/siliscope.conf`.

Settings (`,`) offers three app icons for the launcher and the dock: dark, light and 3D.

## Warnings, history and the bar

- **Warnings:** a notification when memory pressure, chip temperature or free disk space crosses your limit. Turn on "Keep watching when Siliscope is closed" to run `siliscope --watch` as a systemd user service.
- **History:** graphs cover 2 minutes, 15 minutes or 1 hour (`H`). `E` saves what is kept, up to the last hour, as a CSV file in Downloads. History starts afresh each launch.
- **Bar widget:** shows any mix of CPU load, CPU temperature (middle core sensor, hottest in the tooltip), GPU load, memory in use, system watts, download (↓), upload (↑), SSD read (R) and SSD write (W), in the order you tick them. Download and upload sit side by side unless you turn that off. Speeds are in KiB, MiB or GiB a second, shortened to K, M or G. Tick them in its right-click menu or in Siliscope's settings (`,`). Click it for a graph of the last ten minutes, with a button for each figure shown (pin it, drag it by its header, switch °C/°F), with a button to open Siliscope; right-click it to change the figures, open Siliscope's settings or remove it from the bar. Siliscope's settings put it back.

## Keys

The bar along the bottom has buttons for pause, graph range, export, settings and this list. While you are typing in the process search, plain keys go to the search; `Esc` or a click elsewhere gives them back.

| Key | Action |
| --- | --- |
| Space | Pause or resume |
| + / − | Sample faster or slower (0.5 to 5 s) |
| Ctrl + / Ctrl − | Bigger or smaller |
| Ctrl 0 | Normal size |
| R | Restore the panel order |
| D | Show or hide the hardware lists |
| J / K, then Enter | Pick a process and show its details |
| S, K (in the details) | Stop (ask it to quit) or kill (force it), then Enter to confirm |
| C, M, G, V | Sort processes by CPU, RAM, GPU, GPU memory |
| ↑ / ↓ | Scroll |
| / | Search processes |
| A | Group processes by name |
| N | Show more or fewer processes |
| H | Graph range: 2 min, 15 min, 1 h |
| E | Export the history |
| , | Settings |
| ? | Show the shortcuts |
| Q | Quit |

## Where the figures come from, and their limits

Everything is read from `/proc` and `/sys` without root. The sensors are those of the Asahi-family drivers (`macsmc_hwmon`, the Apple GPU driver's `agx_stats` and `gpu_memory`, and `ane_stats`).

- There is no separate CPU power figure: Linux does not report one on this hardware.
- CPU and GPU clocks are the speed asked for, not a measurement. GPU load is what the driver reports, and reads about 10% when nearly idle.
- The driver gives one load for the whole GPU, not one per core. The GPU's squares show how many cores' worth of work that is; which squares are lit has no meaning at present.
- Temperatures show the middle sensor of each group, with the hottest beside it. The "die, hottest point" reading is a single figure from the chip's own sensor controller; on an M1 Max it matches the hottest core sensor.
- GPU use per process is shown only for your own processes, is approximate and tends to read low.
- GPU watts and Neural Engine activity are unverified.
- Tested on a MacBook Pro 16" (M1 Max). Other Apple Silicon machines should work, with any figure they lack shown as —.

## Requirements

Linux on Apple Silicon with the Asahi-family drivers. The app needs Qt 6 (the packages in the install commands) and uses `iw`, if present, for the Wi-Fi name and link speed. The widget needs only Omarchy with its shell plugins (tested on 4.6.1-1). Neither makes network connections or needs administrator rights to run.

## Removing it

```bash
omarchy plugin remove robbie.siliscope                # the bar widget
systemctl --user disable --now siliscope-watch.service # only if you turned on "Keep watching"
rm -f ~/.config/systemd/user/siliscope-watch.service
rm -f ~/.local/bin/siliscope ~/.local/share/applications/siliscope.desktop \
  ~/.local/share/icons/hicolor/scalable/apps/siliscope{,-light}.svg \
  ~/.local/share/icons/hicolor/512x512/apps/siliscope-3d.png
rm -rf ~/.local/share/licenses/siliscope ~/.config/siliscope   # the second is your settings
```

## License

[MIT](LICENSE)
