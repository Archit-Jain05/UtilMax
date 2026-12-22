---
version: 1
slug: "dockit-settings-lib-main-dart"
primary_target: "dockit_settings/lib/main.dart"
related_targets: []
---

Scope: DockIt Settings, the Flutter desktop settings app (dockit_settings/lib/main.dart). Mode: Operate.
Audience and job: DockIt users, newcomers included, setting the dock up and tweaking it; the owner tunes it in seconds. Live changes, no Save. Keep the black, Apple-like feel and SF Pro.
Scope confirmed: dock settings, pinned-app management, workflow pins (name, icon, steps), reset and about.

## Direction contract

THESIS: The dock itself is the header. Your real dock, rendered from your real pins and settings, sits across the top of the window over your own wallpaper and changes the moment a setting does. It refuses the one long scroll and the generic sidebar-of-switches.

OWN-WORLD: Black ground (#000), grouped panels #1C1C1E with hairline dividers #2C2C2E, controls #2C2C2E/#3A3A3C, ink #F5F5F7, secondary #8E8E93 (#98989D on panels), accent #0A84FF for selection and focus, #0060D0 under white text, state green #30D158, red #FF453A. SF Pro Display throughout; CupertinoIcons glyphs. 12 px group radius, 8 px control radius. Native Cupertino segmented controls, switches, sliders, text fields.

STORY: Open from the tray; see your dock exactly as it is; pick a tab; change something and watch the preview follow; manage pins and workflows on their own tabs; leave without saving anything.

FIRST VIEWPORT: Native dark title bar. A preview stage (about 200 px) spanning the window: wallpaper slice with the dock render on it, a Show the dock button at its top right. A centred segmented tab bar: Layout, Look, Motion, Pins, Workflows, General. Below, the tab's grouped panels in two columns (one column when narrow).

FORM: Live dock on top (preview band plus tabs), position 2 on the ordered list; seed:93cd0ef2469a3ba9. Signature move: the live preview re-renders from the real dock (DockIt.exe --render) within half a second of any change, cross-fading.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
