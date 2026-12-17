# Prism Launcher

A Raycast-inspired command palette for Linux, built with Qt 6 and QML. One
keyboard-first overlay for launching apps, switching and tiling windows,
searching clipboard history, doing inline math, opening projects, and running
web searches.

## Features

- **App launcher** — fuzzy search over installed desktop applications
- **Window management** — list, focus, and tile open X11 windows across monitors
- **Workspaces & projects** — scan project folders and open repos/workspaces
  in Code - OSS, Cursor, or Antigravity IDE
- **Clipboard history** — persistent search and paste of copied snippets
- **Inline calculator** — type an expression and get instant results with Enter to copy
- **File search & quicklinks** — search home files (`f `) or query Google (`g `),
  GitHub (`gh `), and StackOverflow (`so `)
- **Split detail preview** — inspect full snippet, app command, or window metadata (`Ctrl+P`)
- **Themes** — Raycast Dark, Raycast Amethyst, and Raycast Light palettes
- **Global hotkey** — `Alt+Space` by default with conflict detection, configurable in Settings
- **Single instance** — `--toggle`, `--clipboard`, `--windows`, `--background` CLI modes

## Download (AppImage)

Download the pre-built standalone `Prism-x86_64.AppImage` from
[GitHub Releases](https://github.com/sharad-77/prism-launcher/releases):

```bash
chmod +x Prism-x86_64.AppImage
./Prism-x86_64.AppImage
```

## Requirements

- Linux with an X11 session (XCB window management and global hotkeys)
- CMake 3.20+
- Ninja (or another CMake generator)
- Qt 6 with the following modules: Core, Gui, Widgets, Quick, QuickControls2,
  Svg, Network
- Qt 5 Compatibility module (`Qt5Compat.GraphicalEffects` QML module)
- X11 development headers
- A C++20 compiler

On Arch/Manjaro:

```bash
sudo pacman -S --needed base-devel cmake ninja \
    qt6-base qt6-declarative qt6-svg qt6-5compat libx11 libxi
```

On Debian/Ubuntu:

```bash
sudo apt install cmake ninja-build g++ \
    qt6-base-dev qt6-declarative-dev qt6-svg-dev qt6-5compat-dev \
    qml6-module-qt5compat-graphicaleffects libx11-dev libxi-dev
```

## Build from source

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "$(nproc)"
```

Run it:

```bash
./build/prism-launcher
```

Install system-wide:

```bash
sudo cmake --install build
```

## Usage

Press `Alt+Space` (default) to toggle the palette.

> **Important notes for `Alt+Space` & background startup:**
> 1. **Prism must be running in the background** for global shortcuts to work (`prism-launcher --background` or after closing it once — it stays in the system tray). Enable **Launch at login (autostart)** in Preferences (`Ctrl+,`) so it starts automatically after reboot.
> 2. **Desktop / Window Manager conflicts (`Alt+Space`):** Most Linux desktops reserve `Alt+Space` by default:
>    - **XFCE:** Window Manager (`xfwm4`) binds `Alt+Space` to *Window operations menu*. Unbind it in *Settings → Window Manager → Keyboard → Window operations menu → Clear* (or run `xfconf-query -c xfce4-keyboard-shortcuts -p "/xfwm4/custom/<Alt>space" -s ""`).
>    - **GNOME / Ubuntu / Cinnamon:** Disable `activate-window-menu` (`Alt+Space`) in *Settings → Keyboard* or run `gsettings set org.gnome.desktop.wm.keybindings activate-window-menu "[]"`.
>    - **KDE Plasma:** KRunner uses `Alt+Space` by default — free it in *System Settings → Shortcuts → KRunner*.
>    - **Existing launcher:** Stop Ulauncher/Albert/Rofi if it is holding `Alt+Space`.
> 3. **Wayland sessions:** Wayland blocks X11/XWayland global key grabs over native Wayland windows. Bind `Alt+Space` in your Desktop Environment's **Custom Shortcuts** to run `prism-launcher --toggle` (or `/path/to/Prism-x86_64.AppImage --toggle`).

| Shortcut | Action |
| --- | --- |
| `Alt+Space` | Show/hide the launcher |
| Type | Search apps, windows, projects, clipboard, or calculate |
| `Up` / `Down`, `Tab` / `Shift+Tab` | Move selection |
| `Enter` | Run the selected action |
| `Alt+1` … `Alt+9` | Run the nth visible result |
| `Ctrl+K` | Open the actions menu for the selection |
| `Ctrl+P` | Toggle split detail preview pane |
| `Ctrl+,` | Open settings |
| `Esc` | Close the launcher |
| `Backspace` on empty input | Leave the current mode |

Prefix commands in the search field: `cb ` (clipboard history), `w ` (open
windows), `code ` / `cur ` / `ag ` (open workspace in Code - OSS / Cursor /
Antigravity), `f ` (files), `g ` / `gh ` / `so ` (web searches).

## Configuration

Settings are stored in:

```
~/.config/prism-launcher/config.json
```

Options include the theme, global hotkey, autostart, maximum result count, and
the project search paths (`~/Projects`, `~/Code`, `~/Developer`, `~/workspace`,
`~/src` by default).

## Packaging an AppImage

The build script bundles the binary, Qt libraries, plugins, and QML modules
into a self-contained AppImage.

1. Download `appimagetool` into `build-tools/`:

   ```bash
   mkdir -p build-tools
   wget -O build-tools/appimagetool-x86_64.AppImage \
       https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
   chmod +x build-tools/appimagetool-x86_64.AppImage
   ```

2. Build:

   ```bash
   ./packaging/build-appimage.sh
   ```

   Use `--skip-build` to reuse an existing build. The result is written to
   `dist/Prism-x86_64.AppImage`.

## License

MIT — see [LICENSE](LICENSE).
