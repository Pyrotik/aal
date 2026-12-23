# AAL – Anti-Lag + Color for CachyOS / XFCE (X11)

## What you get
1. **Anti-Lag (Vulkan layer)** – a Vulkan layer that limits how far the CPU can run ahead of the GPU, like AMD's Anti-Lag 1. You pick which games get it; it works in fullscreen.
2. **Display tab** – brightness, gamma, color temperature, night shift (manual or scheduled).

Saturation uses `vibrant-cli` (libvibrant), which sets the GPU's color matrix (CTM) on X11. install.sh builds it if it's missing; or `paru -S vibrant-cli`.

## Install
```
unzip aal-anticlag-color.zip && cd aal
./install.sh
```
This installs build deps via pacman (vulkan-headers, gcc, python-gobject, gtk3, xorg-xrandr), compiles the layer, registers it with the Vulkan loader, adds an app-menu entry ("AAL Anti-Lag & Color"), and adds an autostart entry for the color daemon. Log out and back in once so the daemon starts.

## Using Anti-Lag
Open the app → **Anti-Lag** tab.
- **Per game:** tick a game. Steam games from every library folder (including other drives and the Flatpak Steam) are listed automatically.
- **All games:** tick "Enable for ALL Vulkan games" for a system-wide switch.
- **Non-Steam games (Lutris, Heroic, Bottles):** type part of the exe name (e.g. `eldenring.exe` or `game`) and press Add. It matches anywhere in the process command line, case-insensitive.
- **Max frames in flight:** 1 = lowest latency, but can lower FPS if your CPU is slow. 2 (default) is a safe balance. 3-4 = closer to no Anti-Lag.
- **Restart the game** after changing anything; settings are read when the game starts.

Settings live in `~/.config/aal/games.conf`, a plain text file you can edit:
```
depth:2
all
steam:1245620
exe:eldenring.exe
```

### How matching works
When a game creates its Vulkan instance, the layer checks `~/.config/aal/games.conf` against the `SteamAppId` environment variable (set by Steam/Proton) and the process command line. If nothing matches, the layer does nothing, so non-selected games are unaffected.

### What it does
After every present, the layer queues an empty GPU submit with a fence that signals when all earlier work is done. Before the next frame's image acquire, it waits on the fence from N frames back (N = max frames in flight). That keeps the CPU from queuing frames far ahead, which is where the extra input lag comes from.

### Check that it loaded
```
VK_LOADER_DEBUG=layer vulkaninfo 2>&1 | grep -i aal
```
Test on any one game without the app: launch with `AAL_FORCE=1` (forces on) or `DISABLE_AAL=1` (forces layer off). Per-launch depth override: `AAL_DEPTH=1`.

## Display tab
- **Saturation:** 0 = monochrome, 1.0 = normal, 2.0 = double. Works in fullscreen (hardware color matrix).
- **Brightness / Gamma / Color temperature:** applied instantly through xrandr gamma ramps (done in the GPU, so it holds in fullscreen).
- **Night shift now:** switches to the night temperature immediately.
- **Night shift on a schedule:** uses From/To in 24h `HH:MM` (e.g. 21:00 → 07:00).
- The daemon re-applies every 15 seconds in case a game resets the ramp. Settings are in `~/.config/aal/color.json`.
- **Reset** restores defaults.

Limits: games or Proton may override gamma on their own; borderless windowed under a compositor behaves the same as fullscreen for this method. Multi-monitor: settings apply to every connected output.

## Troubleshooting
- **Nothing seems to change:** confirm the layer is loaded (command above), then try `AAL_FORCE=1 AAL_DEPTH=1` on a game. If the layer shows up but feel is unchanged, that game's present path may not be affected much; try depth 1.
- **Game crashes on launch:** run once with `DISABLE_AAL=1`. If it then works, untick the game and report the game and driver version.
- **Stutter/lower FPS:** raise max frames in flight to 3.
- **Layer not listed at all:** check `~/.local/share/vulkan/implicit_layer.d/VkLayer_aal.json` exists and the `library_path` file exists.
- **Colors stuck after a crash:** run `xrandr --output <OUTPUT> --brightness 1 --gamma 1:1:1` or use Reset.
- **32-bit Vulkan games:** not covered (64-bit layer only).

## Uninstall
`./uninstall.sh`

## Notes
This is a from-scratch implementation, not AMD's driver feature, and it was compile-checked but not run on AMD hardware. Behavior depends on how each game/DXVK schedules its presents.
