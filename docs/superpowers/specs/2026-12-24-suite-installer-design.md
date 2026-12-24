# UtilMax suite installer: design

Status: waiting for Archit's approval.

## Intent

Archit wants the whole suite to be easy to install: one download that installs UtilMax and any of his other
utilities you tick, in one go. Each app's own release stays exactly as it is, for people who want just one.

## Goals

- One file, `UtilMax-Suite-Setup-<version>.exe`, that installs without internet.
- One checklist: UtilMax (always: the host, DockIt, the colour picker), LiveWall, PocketDesk server, AudioSplit.
  Apps already on the PC start ticked, so running a newer suite updates them.
- A ticked app ends up exactly as if its own installer had been run: same folder, same service or task, same
  Start menu entry, its own entry in Windows' Apps list.
- UtilMax's switches find every app afterwards (its detection paths don't change).
- At most one administrator prompt.

## Non-goals

- Merging the apps into one process, tray icon or settings window (approach C, not chosen).
- Downloading pieces during setup (approach A, not chosen).
- The project tracker: it only works with Archit's own dashboard, so it stays out of the public suite. UtilMax
  keeps its tracker switch for his own copy.
- Code signing.
- Changing what any of the apps do.

## Anti-goals

- A suite install that differs from installing the app on its own.
- Breaking or replacing the existing small `UtilMax-Setup` and `DockIt-Setup`, or any app's own release.
- Personal data in a public download or repo.

## Constraints

- Every installer is Inno Setup 6 (`%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe`).
- LiveWall's and PocketDesk's installers need admin (LiveWall goes to Program Files and adds a SYSTEM service;
  PocketDesk adds an elevated log-on task), and so does Microsoft's .NET installer. UtilMax and AudioSplit install
  per user.
- The pieces are already compressed, so the suite is about the sum of their sizes.

## Approaches

| | How | Trade-off |
|---|---|---|
| A | Small UtilMax setup that downloads each ticked app's own installer from its GitHub release | Tiny download, but needs internet, and AudioSplit has no release to download |
| **B (chosen)** | **One big installer that carries every app's own installer and runs the ticked ones** | **Works offline, versions tested together; large, rebuilt whenever an app changes** |
| C | Rebuild the apps as parts of UtilMax: one folder, one .NET, one tray icon | Most "one app", but reworks four projects |

Archit picked B.

## Design

### What's inside

| Piece | Comes from | Installed by | Admin | Size |
|---|---|---|---|---|
| UtilMax, DockIt, colour picker | this repo's `out\` | the suite itself (same files and registry as `UtilMax.iss`) | no | 10 MB |
| LiveWall 1.4.0 | `D:\Projects\LiveWall\dist\LiveWall-Setup-<v>.exe` (same file as the LiveWall-Engine release) | its own installer | yes | 51 MB |
| PocketDesk server 1.13.0 | `D:\Projects\PocketDeck\desk\installer\Output\PocketDesk-Desk-Setup-<v>.exe` | its own installer | yes | 116 MB |
| AudioSplit 1.0.0 | `D:\Projects\AudioSplit` | **new** Inno installer replacing `install.ps1` | no | about 1 MB |
| .NET 10 Desktop Runtime (x64) | Microsoft's offline installer, fetched when the suite is built | Microsoft's installer, `/install /quiet /norestart`, only if that runtime is missing | yes | 57 MB |

About 235 MB in all. The suite is the first public copy of PocketDesk's laptop installer (the Pocket-Desk
release has only the phone app).

### Setup, as the person sees it

1. Choose apps: one row per app with a line on what it does and its size. Under LiveWall, "Live lock screen" and
   "Start when I sign in"; under PocketDesk, "Type on the lock screen". These pass straight through as that
   app's own installer tasks, with the same defaults its own installer has.
2. Installing: UtilMax's files first, then AudioSplit, then one elevated step for .NET (if missing), LiveWall and
   PocketDesk (if ticked). Windows asks once, and only when that step has something to do.
3. Finish: one line per app, installed or failed (from the sub-installer's exit code), and "Open UtilMax".

Sub-installers run with `/VERYSILENT /SUPPRESSMSGBOX /NORESTART /TASKS="..."`. A failed app doesn't stop the
others. .NET goes first in the elevated step, because UtilMax's settings window and AudioSplit need it.

### Separate releases stay separate

The suite carries the very files each app releases. AudioSplit gets a new public GitHub repo, `AudioSplit`,
with a v1.0.0 release of its new installer (after a scan for personal data).

### Build

`package.ps1 suite` collects the newest installer of each app, builds AudioSplit's installer, fetches the .NET
installer once into a cache, compiles `installer\Suite.iss`, and writes the suite and its SHA-256 to `dist\`.
The release notes list the version of every app inside.

### Uninstall

Each app keeps its own entry in Windows' Apps list and is removed on its own. Uninstalling UtilMax leaves the
others installed, as today. .NET stays (other apps may use it).

## Calls made while writing this (Archit can override)

- AudioSplit's installer lives in its own project (`AudioSplit\installer\AudioSplit.iss`), keeps
  `%LOCALAPPDATA%\Programs\AudioSplit`, and removes the old script's uninstall entry, so there's only one in
  Windows' Apps list.
- The one elevated step reuses UtilMax's existing `--admin` mode.
- The small `UtilMax-Setup` keeps downloading .NET only when it's missing; only the suite bundles it.
- Tested in Windows Sandbox if it's available; otherwise the admin apps are tested only after Archit agrees,
  because it re-installs LiveWall and PocketDesk over the copies he uses.

## Decisions

1. Tracker: left out of the public suite.
2. AudioSplit: new public GitHub repo with its own v1.0.0 release.
3. .NET 10 Desktop Runtime: bundled, so setup works offline.

## Left to the builder

The Inno page code, how versions are read from each installer, exit-code handling, and the Sandbox test script.
