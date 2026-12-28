# UtilMax

Small Windows utilities behind one switch each. UtilMax sits in the tray and starts or stops separate programs. One that is off isn't running at all.

| Utility | What it does | Where it lives |
|---|---|---|
| **DockIt** | A dock for your apps on every screen. Drop an app on it to pin it. | here, `dockit/` |
| **Colour picker** | Ctrl+Alt+C, click any pixel, its colour code is copied. | here, `picker/` |
| **Taskbar auto-hide** | Slides the taskbar out of view at any screen edge and gives its space to your windows. | here, `taskbar/` |
| **Zones** | Your own snap layouts on Win+arrows, with windows grouped by themselves. | here, `zones/` |
| **LiveWall** | Live wallpaper for the desktop and the lock screen. | its own project |
| **AudioSplit** | Plays sound on more than one pair of earphones. | its own project |
| **PocketDesk server** | What the phone's deck connects to. | its own project |
| **Project tracker** | Reports git status to the projects dashboard. | its own project |

Every one of them also works and is released without UtilMax. `ColourPicker.exe`, `TaskbarAutohide.exe` and `Zones.exe` are single files that need nothing else; `DockIt.exe` comes with its settings window in `DockItSettings\`. The other four keep their own installers; UtilMax finds them where those put them, and says so when one isn't installed.

## Install

- **UtilMax-Setup-x.y.z.exe**: UtilMax with DockIt, the colour picker, taskbar auto-hide and Zones. Its window needs Microsoft's .NET 10 Desktop Runtime; setup downloads it only if this PC doesn't have it.
- **DockIt-Setup-x.y.z.exe**: just the dock, with its settings window. Nothing else needed.

Both install for your account only, without administrator rights, into `%LOCALAPPDATA%\Programs`. Windows may warn that the installer isn't signed: choose **More info**, then **Run anyway**. Uninstalling UtilMax first gives every app back what switching it off changed. Your dock pins stay, in case you install DockIt again.

## Use it

Run `UtilMax.exe`. Double-click the tray icon for the window, right-click it for quick switches. The first run changes nothing: it only notes what is already running.

**DockIt**: drag apps, shortcuts, files, folders or links onto the dock to pin them, along it to reorder, off it to unpin (Undo shows for a few seconds). Dropping a document on an app's icon opens it with that app; with Alt, a picture becomes the icon. Click an open app to bring it forward, click again to put it away; Shift-click or middle-click opens another window. While an app fills the screen, the dock hides; to bring it back, push the mouse against the screen edge or press Ctrl+Alt+Space. Click its tray icon for the settings window (right-click for a quick menu): your dock, drawn live across the top, and tabs for layout, look, motion, pins, workflows and general settings. Every change shows on the dock at once; there is no Save.

**Open apps in place**: drag an app off the dock onto a screen edge to open it there, the way Windows snaps a window: the left or right edge for a half, a corner for a quarter, the top for a bar of layouts (halves, two thirds and a third, thirds, a half and two quarters, quarters), or the very top for the whole screen. An app that's already open has its window moved there. Dropping anywhere else still unpins it.

**Workflow pins**: a pin with your own name and icon that runs steps when clicked: open apps, files, folders or links, run commands (in a hidden command prompt, one after another), wait. Make them on the Workflows tab; they're kept in `%APPDATA%\DockIt\workflows`. The first run takes over the pins of a Nexus dock if there is one, otherwise the taskbar's.

**Colour picker**: the wheel zooms, arrow keys move one pixel, Esc cancels. Win+Shift+C works too on PCs where Windows leaves it free.

**Taskbar auto-hide**: Windows only hides a taskbar at the bottom; this one works at the top and the sides too. Touch the screen edge to bring the bar back. Double-click empty taskbar space to pin it (it stays, and windows behind it are resized to sit beside it), again to unpin: it goes at once, wherever the mouse is. Your windows slide along with it. Windows itself always leaves room for the taskbar when you snap windows, even for a hidden one; they slide up into it a moment later, once Windows has made them a group. While it hides by itself it gets a black tint (40%, to look like a dark glass Start menu; 0 to 100% in the settings), and on the empty desktop it stays out unless you switch that off. Windows stops every program for about half a second when it is told about the freed space, so that happens once, when the mouse and keyboard have been still for three seconds.

**Zones**: pick a layout (halves, thirds, a wide centre, a sidebar, four corners, or your own in percent). Win+arrows then move a window between its zones instead of Windows' own halves, and Ctrl+Alt+1 to 9 go straight to one. With no zone that way, Win+Up maximizes and Win+Down minimizes. A window put next to one you resized fills the space that is left. Windows that touch are a group, zones or not: point at the border between two and a bar appears to drag it by, and clicking one brings the rest up behind it; move one away and it is out. While you drag, the windows are covered by plain panels with their icons; they take their new size once, when you let go, so no app tears or stutters on the way. Rest the mouse on the light grip in the middle of the bar for a second and it turns into a swap button: click it and the two sides change places; the windows slide past each other and each fills the place the other had. Win+Z and dragging to a screen edge are still Windows' own, and windows placed that way are grouped too. These aren't Windows' own snap groups, the ones Alt+Tab and Task View show: Windows only links windows it snapped itself, so by dragging, in Snap Assist or with Win+Left and Win+Right, which Zones leaves to Windows as long as the layout is halves without a gap. Windows in other zones, or placed with Ctrl+Alt+1 to 9, aren't in them.

## Build

    .\build.ps1                  # out\UtilMax.exe, DockIt.exe, ColourPicker.exe, TaskbarAutohide.exe, Zones.exe, app\UtilMaxSettings.exe, DockItSettings\
    .\build.ps1 dockit           # one part: host, dockit, picker, taskbar, zones, settings
    .\package.ps1                # dist\: the two installers (installer\*.iss, Inno Setup 6) and zips; the version is in VERSION

Needs TDM-GCC, the .NET 10 SDK and Flutter. No Visual Studio: DockIt's settings window (`dockit_settings/`, Flutter, for Windows, macOS and Linux) gets its Windows launcher from `dockit_settings/launcher/launcher.cpp`, built with g++ against the engine's C interface, after `flutter assemble` compiles the app. `cd dockit_settings; flutter test` checks its settings match the dock's and that pins and workflows round-trip through their files. The settings window needs the .NET 10 Desktop Runtime; the other programs need nothing.

    out\DockIt.exe --selftest ; out\ColourPicker.exe --selftest ; out\TaskbarAutohide.exe --selftest ; out\Zones.exe --selftest ; out\UtilMax.exe --selftest
    out\DockIt.exe --render dock.png 1920 1080 700 125      # draw it without showing it; DOCKIT_Theme=1 etc. try a setting
    out\DockIt.exe --match                                  # which open window belongs to which pin
    out\UtilMax.exe --status                                # what is installed, running and switched on

## How it fits together

- `host/` UtilMax itself. The window writes a switch to `HKCU\Software\UtilMax`; the host watches that key and acts. How each app is started and stopped is in the `Utils()` table: adding a utility is one entry there and a line of text in `settings/`.
- Switching another app off uses that app's own way out, and keeps what it changes under `HKCU\Software\UtilMax\<id>` to put back later: LiveWall's two settings and its startup entry, the tracker's startup entry. PocketDesk runs from an administrator log-on task, so Windows asks for permission; `UtilMax.exe --admin` does only that.
- `settings/` the window (WPF). Running only while it is open.
- `common/draw.h` drawing for DockIt and the colour picker. Everything is drawn only while something moves.
- Pins: `%APPDATA%\DockIt\pins.tsv`. Settings: `HKCU\Software\DockIt`, `HKCU\Software\ColourPicker`, `HKCU\Software\TaskbarAutohide` and `HKCU\Software\Zones`.
