---
name: DockIt Settings
description: The settings window for DockIt, with your real dock across the top. Black, Apple-like, SF Pro, every change live.
colors:
  black: "#000000"
  panel: "#1C1C1E"
  hairline: "#2C2C2E"
  control: "#2C2C2E"
  raised: "#3A3A3C"
  ink: "#F5F5F7"
  muted: "#98989D"
  hint: "#A1A1A6"
  system-blue: "#0A84FF"
  deep-blue: "#0060D0"
  on-blue: "#D6E6FF"
  switch-green: "#30D158"
  danger-red: "#FF6961"
  workflow-indigo: "#5E5CE6"
typography:
  headline:
    fontFamily: "SF Pro Display"
    fontSize: "22px"
    fontWeight: 700
    lineHeight: 1.25
    letterSpacing: "0"
  title:
    fontFamily: "SF Pro Display"
    fontSize: "17px"
    fontWeight: 500
    lineHeight: 1.25
    letterSpacing: "0"
  body:
    fontFamily: "SF Pro Display"
    fontSize: "15px"
    fontWeight: 400
    lineHeight: 1.25
    letterSpacing: "0"
  tab:
    fontFamily: "SF Pro Display"
    fontSize: "14px"
    fontWeight: 400
    lineHeight: 1.25
    letterSpacing: "0"
  label:
    fontFamily: "SF Pro Display"
    fontSize: "13px"
    fontWeight: 400
    lineHeight: 1.25
    letterSpacing: "0"
  button:
    fontFamily: "SF Pro Display"
    fontSize: "13px"
    fontWeight: 500
    lineHeight: 1.25
    letterSpacing: "0"
  caption:
    fontFamily: "SF Pro Display"
    fontSize: "12px"
    fontWeight: 400
    lineHeight: 1.25
    letterSpacing: "0"
rounded:
  control: "8px"
  panel: "12px"
  stage: "14px"
  pill: "999px"
spacing:
  xs: "6px"
  sm: "8px"
  md: "16px"
  lg: "20px"
  group: "22px"
components:
  button:
    backgroundColor: "{colors.control}"
    textColor: "{colors.ink}"
    typography: "{typography.button}"
    rounded: "{rounded.control}"
    padding: "6px 12px"
  button-danger:
    backgroundColor: "{colors.control}"
    textColor: "{colors.danger-red}"
    typography: "{typography.button}"
    rounded: "{rounded.control}"
    padding: "6px 12px"
  icon-button:
    textColor: "{colors.muted}"
    padding: "6px"
    size: "32px"
  group-panel:
    backgroundColor: "{colors.panel}"
    rounded: "{rounded.panel}"
  row:
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    padding: "9px 14px 9px 16px"
    height: "50px"
  text-field:
    backgroundColor: "{colors.control}"
    textColor: "{colors.ink}"
    typography: "{typography.body}"
    rounded: "{rounded.control}"
    padding: "8px 10px"
  segmented:
    backgroundColor: "{colors.control}"
    textColor: "{colors.ink}"
    typography: "{typography.label}"
    padding: "3px 9px"
  segmented-thumb:
    backgroundColor: "{colors.raised}"
  tab-bar:
    backgroundColor: "{colors.control}"
    textColor: "{colors.ink}"
    typography: "{typography.tab}"
    padding: "5px 14px"
  list-row-selected:
    backgroundColor: "{colors.deep-blue}"
    textColor: "{colors.ink}"
    rounded: "{rounded.control}"
    padding: "7px 4px 7px 10px"
  slider:
    width: "180px"
    height: "30px"
  stage:
    backgroundColor: "{colors.raised}"
    rounded: "{rounded.stage}"
    height: "96px"
  stage-pill:
    textColor: "{colors.ink}"
    typography: "{typography.button}"
    rounded: "{rounded.pill}"
    padding: "6px 14px"
---

# Design System: DockIt Settings

## Overview

**Creative North Star: "The Dock Is the Header"**

The window is a black, Apple-like settings app in the owner's own idiom: true black ground, grouped panels of near-black, SF Pro Display everywhere, and native Cupertino controls (sliding segmented controls, switches, sliders, text fields) left in their own shapes. Nothing is decorated. The one picture in the window is the user's real dock, rendered by DockIt itself onto a slice of their own wallpaper, sitting in a rounded stage across the top. It cross-fades to a new render each time a setting changes.

Below the stage a centred segmented tab bar (Layout, Look, Motion, Pins, Workflows, General) replaces the long scroll. Settings tabs lay grouped panels out in two columns. The Pins and Workflows tabs use a list panel on the left and an editor on the right. Density is calm macOS System Settings: rows at least 50 px tall, one plain-language title per row, and a muted line under it when the setting needs explaining.

The native title bar is dark, with its caption colour set to black (DWM caption colour 0), so the window chrome and the page read as one black surface.

**Key Characteristics:**
- True black page; tonal layering (black, then panel, then control, then raised) instead of shadows.
- One family, SF Pro Display, with weights 400, 500 and 700 only.
- System blue for selection, focus and slider fill; system green only on switch tracks.
- Native Cupertino controls, restyled only by colour.
- Live changes with no Save button. The preview stage is the feedback.

## Colors

The palette is Apple's dark system palette, nearly all neutral, with blue as the only accent and green and red each used for one job.

### Primary
- **System Blue** (system-blue): selection and focus. The check mark on the chosen radio row, slider fill, text cursor, the 2 px keyboard-focus ring, and the plus on "Add a step".
- **Deep Blue** (deep-blue): fill for a selected row in the Pins and Workflows lists, darkened so the white text on it stays legible.
- **Blue Mist** (on-blue): the secondary line inside a selected blue list row, where muted grey would vanish.

### Secondary
- **Switch Green** (switch-green): the "on" track of every CupertinoSwitch, and nothing else.
- **Soft Danger Red** (danger-red): text on destructive buttons (Turn off, Remove, Unpin from the dock, Delete workflow). It is lighter than the system red so that it stays readable on the dark control fill.

### Tertiary
- **Workflow Indigo** (workflow-indigo): background of a workflow's default bolt icon until it has its own icon, matching the icon the dock draws.

### Neutral
- **True Black** (black): the page, the scaffold and the native caption bar.
- **Panel** (panel): every grouped panel and list panel.
- **Hairline** (hairline): 0.8 px dividers between rows, inset 16 px from the left inside groups, full width in list panels.
- **Control** (control): fill for buttons, text fields and segmented-control tracks. It has the same value as Hairline but is kept as a separate role.
- **Raised** (raised): segmented-control thumb, the drag proxy for a reordered row, the stage backing before the wallpaper loads, and disabled icon buttons.
- **Ink** (ink): all primary text and icons on dark.
- **Muted** (muted): sub-lines, slider readouts, the version number, drag handles, step numbers and empty-state hints.
- **Hint** (hint): placeholder text in text fields, raised above Muted for contrast.

### Named Rules
**The One Accent Rule.** Blue means "this is chosen" or "this has focus". Green means "this switch is on" and appears nowhere else. Red appears only as text on a destructive button. Don't add a fourth colour to the UI.

**The Tonal Ladder Rule.** Depth goes black, then panel, then control, then raised, always in that order. A control never sits directly on black without a panel, except for the tab bar and the stage pill.

## Typography

**Display Font:** SF Pro Display (the owner's system font; the family is named directly, with no fallback declared)
**Body Font:** SF Pro Display
**Label Font:** SF Pro Display; numbers in slider readouts, the version and step numbers use tabular figures.

**Character:** a single Apple face at small, calm sizes. Hierarchy comes from size and a step up to medium weight, never from colour or capitals. All styles use a line height of 1.25 and zero letter spacing, and come from the one `ts()` helper.

### Hierarchy
- **Headline** (700, 22 px): the name of the pin or workflow at the top of an editor, beside its 64 px icon.
- **Title** (500, 17 px): group titles above a panel, and list-panel titles ("37 on the dock").
- **Body** (400, 15 px): row titles, text-field contents, list item names, readouts and hints.
- **Tab** (400, 14 px): the main segmented tab bar; also the stage's empty message and list empty states.
- **Label** (400, 13 px): sub-lines under rows and segment labels inside row controls.
- **Button** (500, 13 px): button labels and the "Show the dock" pill.
- **Caption** (400, 12 px): what a pin opens, under its name in a list.

### Named Rules
**The Sentence Case Rule.** Every label is plain sentence-case English: "Distance from the edge", "Pins and workflows". There are no uppercase labels and no small tags above group titles; the 17 px medium title is the only heading.

## Layout

A single window, at least 860 × 600 logical px, laid out from top to bottom:

1. **Stage.** Inset 16 px at the sides and 12 px at the top. It is 96 px tall when the dock is on the top or bottom edge (only the dock's band, with room for the icon being pointed at and its name), and 164 px tall for the left or right edge. The wallpaper fills the width and is aligned to the dock's edge.
2. **Tab bar.** Centred, with 14 px above and below.
3. **Page.** 16 px side padding. Settings tabs use two equal columns with a 20 px gutter when the page is at least 900 px wide. Below that, the right column stacks under the left. Groups are 22 px apart, and a scrolling page ends with 20 px of bottom padding.
4. **Pins and Workflows.** A fixed 330 px list panel that fills the page height, a 20 px gap, then a scrolling editor. An editor opens with a 64 px icon, a 16 px gap and the headline, then 20 px before its first group. An empty editor shows a centred muted hint 40 px from the top.

Rows have 16 px padding on the left and 14 px on the right, 9 px vertically, and a 16 px gap before the trailing control. Step rows use 16 px on both sides and 10 px vertically. Sliders are 180 × 30 px, followed by a 58 px right-aligned readout.

**The Wide Row Rule.** When a row's control is wide (the four- and three-way Effect segments), its sub-line moves below the control and spans the full row instead of squeezing the title.

## Elevation & Depth

The window is flat: no shadows anywhere in the settings UI. Depth comes only from the tonal ladder (see Colors). The preview stage is the one framed object. It has a 1 px white hairline at 12 % alpha (#FFFFFF1F) drawn over its rounded clip, and the "Show the dock" pill on it is 70 % black (#000000B3) with a 20 % white border (#FFFFFF33), so it reads on any wallpaper. Hover is a 6 % white wash (#FFFFFF0F) on rows you can click.

**The Flat Panel Rule.** Panels never cast shadows or carry borders. A panel is separated from black by its fill alone.

## Shapes

Gently rounded and consistent: 8 px for controls (buttons, fields, selected list rows, the drag proxy), 12 px for panels, 14 px for the stage, and a full pill only for the floating "Show the dock" button. Panels clip their contents, so hover washes on rows inside a group stay square and the panel's corners do the rounding. Icon placeholders use a radius of 22 % of their size, like an app-icon squircle. Native Cupertino controls keep their own geometry.

## Components

### Buttons
Quiet and native: a small CupertinoButton on the control fill.
- **Shape:** gently rounded (8 px).
- **Default:** ink text in 13 px medium on the control fill, 6 px × 12 px padding.
- **Danger:** same button, with text in soft danger red. Destructive actions on workflows and resets also go through a CupertinoAlertDialog with a destructive action.
- **Icon button:** a 17 px CupertinoIcon in muted grey on a 32 px square hit area with no fill, always with a semantic label. When disabled the icon turns raised grey.
- **Stage pill:** "Show the dock", pinned 10 px from the stage's top-right corner.

### Rows and Groups
The core unit. A group is a 17 px medium title (4 px inset, 8 px above the panel) over a 12 px-radius panel of rows divided by inset hairlines.
- **Row:** 50 px minimum height. Body title, an optional two-line muted sub-line 2 px below it, and the control on the right.
- **Disabled row:** 45 % opacity and ignores the pointer. Its sub-line says why ("Only for Magnify").
- **Choice row:** a whole clickable row with a 18 px blue check mark when chosen. There is no fill; the check alone marks the choice.
- **Keyboard:** clickable rows take Tab focus, react to Enter and Space, and show a 2 px system-blue focus border.

### Inputs / Fields
- **Style:** CupertinoTextField on the control fill, 8 px radius, 8 px × 10 px padding, 15 px ink text, hint-grey placeholder, blue cursor.
- **Field row:** a row title with a 300 px field on the right. Pin edits are saved 700 ms after typing stops.

### Navigation
- **Tab bar:** a CupertinoSlidingSegmentedControl on the control fill with a raised thumb, six 14 px labels with 14 px × 5 px padding, centred under the stage. There is no sidebar.
- **In-row segments:** the same control with 13 px labels and 9 px × 3 px padding, used for any choice between two and five options.

### List Panel
A panel that fills the column height. Its header has the title and its actions (16 px padding on the left, 12 px on top), then a hairline, then a scrolling list with 6 px padding, then an optional hairline and a footer row. List rows have a 28 px icon, a body name and a caption line. The selected row is filled deep blue with 8 px corners, and its caption turns blue mist. The Pins list can be reordered from a muted grip on the right of each row, which shows a grab cursor.

### Preview Stage (signature)
The user's real dock, rendered by `DockIt.exe --render`, on their wallpaper inside a 14 px-radius frame. A change to any setting schedules a new render 250 ms later, which cross-fades in over 220 ms with easeOutCubic.

## Do's and Don'ts

### Do:
- **Do** put every new setting in a titled group as a row: a plain-language title, plus a one-line muted sub-line when a newcomer would need it.
- **Do** use native Cupertino controls restyled only with the palette tokens: segmented for choices, switch for on/off, a 180 × 30 px slider with a tabular readout for amounts.
- **Do** apply changes immediately and let the stage show them. There is no Save button.
- **Do** use the wide row whenever a trailing control would squeeze the title.
- **Do** give every clickable custom element hover, keyboard focus (2 px system blue) and Enter or Space activation, as `_Tappable` does.

### Don't:
- **Don't** add shadows, borders or gradients to panels. Depth comes from the tonal ladder.
- **Don't** use System Blue as a fill under white text. Use Deep Blue.
- **Don't** use the system red (#FF453A) for danger text on dark controls. Use Soft Danger Red.
- **Don't** use green for anything but a switch that is on.
- **Don't** put small uppercase labels above group titles, or use any face other than SF Pro Display.
- **Don't** go back to one long scroll or a sidebar of switches. Settings live under the tab bar in two columns.
