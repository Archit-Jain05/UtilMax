# Product

<!-- impeccable:product-schema 1 -->

## Platform

web

(Desktop app, not a website: DockIt's settings window is a Flutter desktop window. Windows 11 first; it must not look wrong on macOS, which comes next. Linux is possible but not a priority.)

## Users

- The owner, who uses DockIt daily on a Windows 11 laptop (1920×1080 at 125 %) with a second monitor at times, alongside a Rainmeter widget suite.
- Anyone who downloads the public DockIt or UtilMax releases: Windows users who want a Mac-style dock, often coming from Winstep Nexus. They meet the settings for the first time, so every setting has to explain itself.

## Product Purpose

UtilMax is a light Windows utility host (PowerToys-like, much lighter) that switches its utilities on and off: LiveWall, DockIt, a colour picker, the PocketDesk server, AudioSplit and a project tracker. Each utility is also released on its own.

DockIt is a dock for your apps on every screen. Its settings window is where the dock is configured and its pinned apps are managed. Success: a newcomer can find and understand any setting without guessing, and the owner can tune the dock in seconds.

## Positioning

Everything Nexus users love (drag and drop to pin, every app one click away, positions, themes, animations), but on every screen, weighing almost nothing, and free. The dock costs about 12 MB at rest; the settings window runs only while it is open.

## Operating Context

- Opened from the DockIt tray icon (click) or the dock's right-click menu ("Settings..."); also part of UtilMax.
- Changes apply to the running dock instantly: no Save button. The dock may be visible behind or beside the window while settings are changed.
- Used occasionally: to set the dock up, then for small tweaks.

## Capabilities and Constraints

- Settings are DWORDs in `HKCU\Software\DockIt`, mirrored from the `kCfg` table in `dockit/core.h` (a test checks the two match). Elsewhere than Windows they are kept in `~/.config/dockit/settings.json`.
- Settings: edge (bottom, top, left, right), fill the width with side margins or align (start, centre, end), every screen or main screen only, distance from the edge; hide mode (when an app fills the screen, always until the edge is pushed, never, never with windows stopping above it); bring it back by edge push and Ctrl+Alt+Space; theme (Night, Light, Clear, Pulse, Accent), bar solidity, icon size, least space between icons, reflection, names, dots under open apps, icon shadows; pointing effect (none, magnify, bounce, glow) and magnified size; opening effect (none, bounce, ripple); puff on unpin; lock the pins; tray icon; start with Windows (only when DockIt runs without UtilMax).
- Pinned apps live in `%APPDATA%\DockIt\pins.tsv` (name, target, arguments, icon, start folder; a target of `|` is a divider). On the dock, pins are added by drag and drop, reordered by dragging, unpinned by dragging off (with Undo), renamed and re-iconed from the right-click menu. Confirmed scope for the settings window: manage pinned apps (see the list, reorder, rename, change icons, unpin, add apps) and a reset/about area (reset to defaults, version, open the pins and settings folder).
- Workflow pins: a pin with its own name and icon that, when clicked, performs a set of steps the user chose, such as opening apps, files, folders or links and running commands, in order (target `workflow:<id>`, steps in `%APPDATA%\DockIt\workflows\<id>.tsv`: open, run, wait). Created and edited on the settings window's Workflows tab.
- Built with Flutter but without Visual Studio: the Windows launcher is hand-written C++ (`dockit_settings/launcher/launcher.cpp`) against the engine's C interface. Only pure-Dart packages work (dart:ffi is fine); Flutter plugins with native Windows code do not register.
- The dock itself only runs on Windows.

## Brand Commitments

Stated by the owner during this project:
- The dock should look like a MacBook dock: one flat colour, no gradient, black, barely see-through (90 % solid).
- SF Pro is the owner's system font (Segoe UI is substituted with SF Pro Display on his PC).
- The owner's desktop is the dark, Apple-like "Pulse" widget suite: black cards with soft borders.
- Names: DockIt, UtilMax.

## Evidence on Hand

- App icon: `icons/dockit.png`, `icons/dockit.ico` (made by `icons/make.py`).
- The real dock renders itself to an image: `out\DockIt.exe --render out.png 1920 1080 <mouse> 125`.
- Pinned app icons come from the apps themselves (the owner's 37 pins, imported from Nexus).
- No testimonials, users counts, reviews or press exist; none may be invented.

## Product Principles

1. Live, not saved: every change shows on the dock at once.
2. Self-explanatory: a newcomer understands each setting from its name and one line.
3. Weightless: nothing runs or costs memory while the window is closed.
4. Drag and drop first: the window complements pinning on the dock, never replaces it.
5. One dock, every screen.
