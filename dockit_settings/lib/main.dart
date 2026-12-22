// DockIt Settings. Your real dock sits across the top and follows every change; the settings sit under it in tabs.
// Everything is live: there is no Save. Data and the dock program: data.dart.
import 'dart:async';
import 'dart:io';

import 'package:flutter/cupertino.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

import 'data.dart';

// ---------------------------------------------------------------- the look: black, Apple-like, SF Pro
const kFont = 'SF Pro Display';
const kBlack = Color(0xFF000000);
const kPanel = Color(0xFF1C1C1E);
const kLine = Color(0xFF2C2C2E);
const kControl = Color(0xFF2C2C2E);
const kRaised = Color(0xFF3A3A3C);
const kInk = Color(0xFFF5F5F7);
const kMuted = Color(0xFF98989D);
const kBlue = Color(0xFF0A84FF);
const kDeepBlue = Color(0xFF0060D0); // under white text
const kOnBlue = Color(0xFFD6E6FF);
const kGreen = Color(0xFF30D158);
const kRed = Color(0xFFFF6961); // (lighter than system red: readable on the dark buttons)
const kHint = Color(0xFFA1A1A6); // placeholder text in fields

TextStyle ts(double size, {FontWeight w = FontWeight.w400, Color c = kInk, bool tabular = false}) => TextStyle(
    fontFamily: kFont, fontSize: size, fontWeight: w, color: c, letterSpacing: 0, decoration: TextDecoration.none, height: 1.25,
    fontFeatures: tabular ? const [FontFeature.tabularFigures()] : null);

/// --tab pins [--pick 2]: open on that tab, with that pin (or workflow) picked.
void main(List<String> args) {
  String? arg(String k) {
    final i = args.indexOf(k);
    return i >= 0 && i + 1 < args.length ? args[i + 1] : null;
  }

  runApp(SettingsApp(tab: Tab.values.where((t) => t.name == arg('--tab')).firstOrNull, pick: int.tryParse(arg('--pick') ?? '')));
}

class SettingsApp extends StatelessWidget {
  const SettingsApp({super.key, this.tab, this.pick});
  final Tab? tab;
  final int? pick;

  @override
  Widget build(BuildContext context) => CupertinoApp(
        title: 'DockIt Settings',
        debugShowCheckedModeBanner: false,
        theme: CupertinoThemeData(brightness: Brightness.dark, primaryColor: kBlue, scaffoldBackgroundColor: kBlack, textTheme: CupertinoTextThemeData(textStyle: ts(15))),
        home: Home(tab: tab ?? Tab.layout, pick: pick),
      );
}

enum Tab { layout, look, motion, pins, workflows, general }

const kTabNames = {Tab.layout: 'Layout', Tab.look: 'Look', Tab.motion: 'Motion', Tab.pins: 'Pins', Tab.workflows: 'Workflows', Tab.general: 'General'};

class Home extends StatefulWidget {
  const Home({super.key, this.tab = Tab.layout, this.pick});
  final Tab tab;
  final int? pick;

  @override
  State<Home> createState() => _HomeState();
}

class _HomeState extends State<Home> {
  final Store store = Platform.isWindows ? RegistryStore() : FileStore();
  late Map<String, int> v = withDefaults(store.read());
  late bool? boot = store.boot;
  late Tab tab = widget.tab;
  final drag = <String, double>{}; // a slider while it's being dragged: written when let go

  List<Pin> pins = readPins();
  Map<String, File> icons = {};
  DateTime? pinsStamp = pinsFile.existsSync() ? pinsFile.lastModifiedSync() : null;
  Pin? picked; // on the Pins tab
  String? flow; // the workflow open on the Workflows tab
  List<Step> steps = [];

  File? preview, paper = wallpaper();
  int renders = 0;
  final version = hasDock ? fileVersion(dockExe) : '';
  Timer? poll, redraw, saving;

  @override
  void initState() {
    super.initState();
    final flows = pins.where((p) => p.workflow).toList(), n = widget.pick;
    if (n != null && tab == Tab.pins && n < pins.length) picked = pins[n];
    if (n != null && tab == Tab.workflows && n < flows.length) {
      flow = flows[n].workflowId;
      steps = readSteps(flow!);
    }
    refreshPictures();
    // the dock's own menu, and drags on the dock, change these too while this is open
    poll = Timer.periodic(const Duration(seconds: 2), (_) {
      final n = withDefaults(store.read()), b = store.boot;
      if (!mapEquals(n, v) || b != boot) {
        setState(() => (v = n, boot = b));
        schedulePreview();
      }
      final st = pinsFile.existsSync() ? pinsFile.lastModifiedSync() : null;
      if (st != pinsStamp && saving == null) reloadPins();
    });
  }

  @override
  void dispose() {
    poll?.cancel();
    redraw?.cancel();
    saving?.cancel();
    super.dispose();
  }

  // ---------------------------------------------------------------- changing things
  void put(String k, int x) {
    setState(() => v[k] = x);
    store.write(k, x);
    schedulePreview();
  }

  void schedulePreview() {
    redraw?.cancel();
    redraw = Timer(const Duration(milliseconds: 250), drawPreview);
  }

  Future<void> drawPreview() async {
    final n = ++renders, f = await renderPreview(n);
    if (!mounted || n != renders || f == null) return;
    final old = preview;
    setState(() => preview = f);
    Future.delayed(const Duration(seconds: 1), () {
      if (old != null && old.existsSync()) old.deleteSync();
    });
  }

  Future<void> refreshPictures() async {
    drawPreview();
    final m = await exportIcons(pins);
    if (mounted) setState(() => icons = {...icons, ...m});
  }

  void reloadPins() {
    setState(() {
      final was = picked?.look;
      pins = readPins();
      pinsStamp = pinsFile.existsSync() ? pinsFile.lastModifiedSync() : null;
      picked = pins.where((p) => p.look == was).firstOrNull;
    });
    refreshPictures();
  }

  /// Pins changed here: written (a moment later while typing), and the dock told.
  void savePins({bool now = true, bool pictures = false}) {
    saving?.cancel();
    void go() {
      writePins(pins);
      saving = null;
      pinsStamp = pinsFile.lastModifiedSync();
      if (pictures) {
        refreshPictures();
      } else {
        schedulePreview();
      }
    }

    if (now) {
      go();
    } else {
      saving = Timer(const Duration(milliseconds: 700), go);
    }
  }

  Future<void> addApp() async {
    final f = pickFile('Pin an app to the dock', [('Apps and shortcuts', '*.exe;*.lnk;*.url'), ('Any file or folder', '*.*')], shortcuts: true);
    if (f == null) return;
    await dockWait(['--pin', f]);
    reloadPins();
    setState(() => picked = pins.lastOrNull);
  }

  void addDivider() {
    final at = picked == null ? pins.length : pins.indexOf(picked!) + 1;
    setState(() => pins.insert(at, Pin(name: 'Divider', target: '|')));
    savePins();
  }

  void changeIcon(Pin p) {
    final f = pickFile('Choose an icon', [('Icons and pictures', '*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.exe;*.dll')]);
    if (f == null) return;
    setState(() => p.icon = f);
    savePins(pictures: true);
  }

  Future<void> unpin(Pin p) async {
    if (p.workflow && !await confirm('Delete "${p.name}"?', 'Its steps are deleted too.', 'Delete')) return;
    setState(() {
      pins.remove(p);
      if (identical(picked, p)) picked = null;
      if (p.workflow && flow == p.workflowId) flow = null;
    });
    if (p.workflow && workflowFile(p.workflowId).existsSync()) workflowFile(p.workflowId).deleteSync();
    savePins();
  }

  void newWorkflow() {
    final id = newWorkflowId(), p = Pin(name: 'New workflow', target: 'workflow:$id');
    writeSteps(id, [Step(StepKind.open)]);
    setState(() {
      pins.add(p);
      flow = id;
      steps = readSteps(id);
    });
    savePins(pictures: true);
  }

  void openWorkflow(Pin p) => setState(() => (flow = p.workflowId, steps = readSteps(p.workflowId)));

  void saveSteps() => writeSteps(flow!, steps);

  Future<bool> confirm(String title, String body, String action) async =>
      await showCupertinoDialog<bool>(
        context: context,
        builder: (c) => CupertinoAlertDialog(title: Text(title), content: Text(body), actions: [
          CupertinoDialogAction(isDefaultAction: true, onPressed: () => Navigator.pop(c, false), child: const Text('Cancel')),
          CupertinoDialogAction(isDestructiveAction: true, onPressed: () => Navigator.pop(c, true), child: Text(action)),
        ]),
      ) ??
      false;

  // ---------------------------------------------------------------- the window
  @override
  Widget build(BuildContext context) => CupertinoPageScaffold(
        child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          stage(),
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 14, 16, 14),
            child: Center(
              child: CupertinoSlidingSegmentedControl<Tab>(
                groupValue: tab,
                backgroundColor: kControl,
                thumbColor: kRaised,
                children: {for (final e in kTabNames.entries) e.key: Padding(padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 5), child: Text(e.value, style: ts(14)))},
                onValueChanged: (t) => setState(() => tab = t!),
              ),
            ),
          ),
          Expanded(child: page()),
        ]),
      );

  // The dock, drawn by the dock, on the desktop picture.
  Widget stage() {
    final e = v['Edge']!, horz = e < 2;
    final at = switch (e) { 1 => Alignment.topCenter, 2 => Alignment.centerLeft, 3 => Alignment.centerRight, _ => Alignment.bottomCenter };
    return Padding(
      padding: const EdgeInsets.fromLTRB(16, 12, 16, 0),
      child: Container(
        height: horz ? 96 : 164, // along the top or bottom: just the dock's band, with room for the pointed-at icon and its name
        clipBehavior: Clip.antiAlias,
        foregroundDecoration: BoxDecoration(borderRadius: BorderRadius.circular(14), border: Border.all(color: const Color(0x1FFFFFFF))),
        decoration: BoxDecoration(color: kRaised, borderRadius: BorderRadius.circular(14)),
        child: Stack(fit: StackFit.expand, children: [
          if (paper != null) Image.file(paper!, fit: horz ? BoxFit.fitWidth : BoxFit.cover, alignment: at, filterQuality: FilterQuality.medium),
          AnimatedSwitcher(
            duration: const Duration(milliseconds: 220),
            switchInCurve: Curves.easeOutCubic,
            layoutBuilder: (now, before) => Stack(fit: StackFit.expand, children: [...before, ?now]), // (filling the stage, so the dock sits at its edge)
            child: preview == null
                ? Center(key: const ValueKey('none'), child: Text(hasDock ? '' : 'The preview needs DockIt.exe beside this window.', style: ts(14, c: kMuted)))
                : Image.file(preview!, key: ValueKey(preview!.path), fit: horz ? BoxFit.fitWidth : BoxFit.fitHeight, alignment: at, filterQuality: FilterQuality.medium, gaplessPlayback: true),
          ),
          if (hasDock)
            Positioned(
              top: 10,
              right: 10,
              child: DecoratedBox(
                decoration: BoxDecoration(color: const Color(0xB3000000), borderRadius: BorderRadius.circular(999), border: Border.all(color: const Color(0x33FFFFFF))),
                child: CupertinoButton(
                  sizeStyle: CupertinoButtonSize.small,
                  padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 6),
                  onPressed: () => dock([]),
                  child: Text('Show the dock', style: ts(13, w: FontWeight.w500)),
                ),
              ),
            ),
        ]),
      ),
    );
  }

  Widget page() => switch (tab) {
        Tab.layout => columns([
            group('Position', [
              row('Edge of the screen', trailing: seg('Edge', ['Bottom', 'Top', 'Left', 'Right'])),
              row('Fill the width', sub: 'The bar runs from side to side, icons spread evenly', trailing: toggle('Stretch')),
              if (v['Stretch'] == 1) row('Space at the sides', trailing: slider('Margin', ' px', max: 200)) else row('Align', trailing: seg('Align', ['Start', 'Centre', 'End'])),
              row('Distance from the edge', trailing: slider('Offset', ' px')),
              row('Show on', trailing: seg('Screens', ['Every screen', 'Main screen'])),
            ]),
          ], [
            group('Hide the dock', [
              for (final (i, t, s) in [
                (0, 'When an app fills the screen', 'Shows again when you push the edge'),
                (1, 'Always', 'Until you push the edge or press Ctrl+Alt+Space'),
                (2, 'Never', 'Stays in front of everything'),
                (3, 'Never, and keep room for it', 'Maximised windows end where the dock begins'),
              ])
                tap(row(t, sub: s, trailing: v['Hide'] == i ? const Icon(CupertinoIcons.check_mark, color: kBlue, size: 18) : const SizedBox(width: 18)), () => put('Hide', i),
                    selected: v['Hide'] == i),
            ]),
            group('Bring it back', [
              row('Push the mouse against the edge', trailing: toggle('EdgePush')),
              row('Ctrl+Alt+Space', sub: 'Shows the dock for a few seconds', trailing: toggle('Hotkey')),
            ]),
            group('Open apps in place', [
              row('Drag an app to a screen edge', sub: 'It opens there: a half at the sides, a quarter in the corners, more layouts at the top', trailing: toggle('Snap')),
            ]),
          ]),
        Tab.look => columns([
            group('Bar', [
              row('Theme', trailing: seg('Theme', ['Night', 'Light', 'Clear', 'Pulse', 'Accent'])),
              row('How solid', sub: 'How much of the desktop shows through', trailing: slider('Opacity', ' %', step: 5)),
            ]),
            group('Names and dots', [
              row('Show names', sub: 'The app\'s name when you point at it', trailing: toggle('Labels')),
              row('Dot under open apps', trailing: toggle('Dots')),
            ]),
          ], [
            group('Icons', [
              row('Icon size', sub: 'Smaller when they wouldn\'t all fit', trailing: slider('IconSize', ' px')),
              row(v['Stretch'] == 1 ? 'Least space between icons' : 'Space between icons', trailing: slider('Gap', ' px')),
              row('Reflection', sub: 'A mirror image on the bar under each icon', trailing: slider('Reflection', ' %', step: 5, zero: 'Off')),
              row('Icon shadows', trailing: toggle('Shadows')),
            ]),
          ]),
        Tab.motion => columns([
            group('When you point at an app', [
              row('Effect', sub: const ['Icons stay as they are', 'Icons near the pointer grow, like a Mac dock', 'The icon hops up once', 'A glow in the icon\'s own colour'][v['Hover']!], wide: true, trailing: seg('Hover', ['Nothing', 'Magnify', 'Bounce', 'Glow'])),
              row('Size when pointed at', sub: v['Hover'] == 1 ? null : 'Only for Magnify', enabled: v['Hover'] == 1, trailing: slider('Magnify', ' %', step: 10)),
            ]),
          ], [
            group('When you open an app', [
              row('Effect', sub: const ['No animation', 'The icon bounces while the app starts', 'A ripple spreads along the bar'][v['Launch']!], wide: true, trailing: seg('Launch', ['Nothing', 'Bounce', 'Ripple'])),
            ]),
            group('When you unpin an app', [
              row('Puff of smoke', sub: 'A small cloud where you drag an app off the dock', trailing: toggle('RemovePuff')),
            ]),
          ]),
        Tab.pins => pinsPage(),
        Tab.workflows => workflowsPage(),
        Tab.general => columns([
            group('DockIt', [
              row('Icon in the system tray', sub: 'Click it to open these settings', trailing: toggle('Tray')),
              if (boot != null) row('Start with Windows', trailing: CupertinoSwitch(value: boot!, activeTrackColor: kGreen, onChanged: (b) => setState(() => store.boot = boot = b))),
              if (hasDock) row('Turn off DockIt', sub: 'Until you start it again', trailing: button('Turn off', () => dock(['--quit']), danger: true)),
            ]),
            group('Reset', [
              row('Reset all settings', sub: 'Your pins and workflows stay as they are', trailing: button('Reset…', () async {
                if (!await confirm('Reset all settings?', 'Every setting goes back to how DockIt comes. Your pins and workflows stay.', 'Reset')) return;
                store.reset();
                setState(() => v = withDefaults(store.read()));
                schedulePreview();
              })),
            ]),
          ], [
            group('About', [
              row('Version', trailing: Text(version.isEmpty ? 'Unknown' : version, style: ts(15, c: kMuted, tabular: true))),
              row('Pins and workflows', sub: dataDir, trailing: button('Show in Explorer', () => Process.start('explorer.exe', [dataDir]))),
            ]),
          ]),
      };

  // ---------------------------------------------------------------- Pins
  Widget pinsPage() => Padding(
        padding: const EdgeInsets.fromLTRB(16, 0, 16, 16),
        child: Row(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          SizedBox(
            width: 330,
            child: listPanel(
              title: pins.isEmpty ? 'No apps pinned' : '${pins.where((p) => !p.divider).length} on the dock',
              actions: [button('Add app…', addApp), button('Add divider', addDivider)],
              empty: 'Drop apps on the dock, or add one here.',
              items: pins,
              itemBuilder: (p) => pinRow(p, identical(picked, p), () => setState(() => picked = p)),
              onReorder: (a, b) {
                setState(() => pins.insert(b, pins.removeAt(a)));
                savePins();
              },
              footer: row('Lock the pins', sub: 'No pinning, moving or unpinning by dragging', trailing: toggle('Locked')),
            ),
          ),
          const SizedBox(width: 20),
          Expanded(child: SingleChildScrollView(padding: const EdgeInsets.only(bottom: 24), child: picked == null ? hint('Pick an app on the left to rename it, give it another icon or unpin it.') : pinEditor(picked!))),
        ]),
      );

  Widget pinEditor(Pin p) {
    if (p.divider) {
      return group('Divider', [
        row('Separates groups of apps on the dock', trailing: button('Remove', () => unpin(p), danger: true)),
      ]);
    }
    if (p.workflow) {
      return group(p.name, [
        row('This is a workflow', sub: 'Its steps are on the Workflows tab', trailing: button('Edit steps', () => setState(() => (tab = Tab.workflows, flow = p.workflowId, steps = readSteps(p.workflowId))))),
      ]);
    }
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      Row(children: [
        icon(p, 64),
        const SizedBox(width: 16),
        Expanded(child: Text(p.name, style: ts(22, w: FontWeight.w700), overflow: TextOverflow.ellipsis)),
      ]),
      const SizedBox(height: 20),
      group('On the dock', [
        field('Name', p.name, (x) => setState(() => p.name = x), key: 'name ${p.look}'),
        row('Icon', sub: p.icon.isEmpty ? 'The app\'s own' : p.icon, trailing: Row(mainAxisSize: MainAxisSize.min, children: [
          if (p.icon.isNotEmpty) ...[
            button('Use the app\'s own', () {
              setState(() => p.icon = '');
              savePins(pictures: true);
            }),
            const SizedBox(width: 8),
          ],
          button('Change…', () => changeIcon(p)),
        ])),
      ]),
      group('What it opens', [
        row('Opens', sub: p.target, trailing: p.target.contains(':\\') ? button('Show in Explorer', () => Process.start('explorer.exe', ['/select,', p.target])) : null),
        field('Arguments', p.args, (x) => p.args = x, key: 'args ${p.look}', hint: 'None'),
        field('Start in', p.dir, (x) => p.dir = x, key: 'dir ${p.look}', hint: 'The app\'s own folder'),
      ]),
      Align(alignment: Alignment.centerLeft, child: button('Unpin from the dock', () => unpin(p), danger: true)),
    ]);
  }

  Widget pinRow(Pin p, bool on, VoidCallback onTap) => tap(
        Padding(
          padding: const EdgeInsets.fromLTRB(10, 7, 4, 7),
          child: Row(children: [
            p.divider ? const SizedBox(width: 28, child: Center(child: SizedBox(width: 2, height: 22, child: ColoredBox(color: kMuted)))) : icon(p, 28),
            const SizedBox(width: 12),
            Expanded(
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                Text(p.divider ? 'Divider' : p.name, style: ts(15, c: p.divider && !on ? kMuted : kInk), overflow: TextOverflow.ellipsis),
                if (!p.divider) Text(p.workflow ? 'Workflow' : describe(p.target), style: ts(12, c: on ? kOnBlue : kMuted), overflow: TextOverflow.ellipsis),
              ]),
            ),
          ]),
        ),
        onTap,
        selected: on,
        fill: true,
      );

  // ---------------------------------------------------------------- Workflows
  Widget workflowsPage() {
    final flows = pins.where((p) => p.workflow).toList(), open = flows.where((p) => p.workflowId == flow).firstOrNull;
    return Padding(
      padding: const EdgeInsets.fromLTRB(16, 0, 16, 16),
      child: Row(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        SizedBox(
          width: 330,
          child: listPanel(
            title: flows.isEmpty ? 'No workflows yet' : '${flows.length} ${flows.length == 1 ? 'workflow' : 'workflows'}',
            actions: [button('New workflow', newWorkflow)],
            empty: 'A workflow is a pin with your own name and icon. Clicking it on the dock opens apps, files or links and runs commands, one after another.',
            items: flows,
            itemBuilder: (p) => pinRow(p, p.workflowId == flow, () => openWorkflow(p)),
          ),
        ),
        const SizedBox(width: 20),
        Expanded(child: SingleChildScrollView(padding: const EdgeInsets.only(bottom: 24), child: open == null ? hint('Pick a workflow on the left, or make a new one.') : flowEditor(open))),
      ]),
    );
  }

  Widget flowEditor(Pin p) => Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        Row(children: [
          icon(p, 64),
          const SizedBox(width: 16),
          Expanded(child: Text(p.name, style: ts(22, w: FontWeight.w700), overflow: TextOverflow.ellipsis)),
          if (hasDock) button('Run now', () => dock(['--workflow', p.workflowId])),
        ]),
        const SizedBox(height: 20),
        group('On the dock', [
          field('Name', p.name, (x) => setState(() => p.name = x), key: 'name ${p.target}'),
          row('Icon', sub: p.icon.isEmpty ? 'A bolt, until you pick one' : p.icon, trailing: button('Change…', () => changeIcon(p))),
        ]),
        group('Steps, in order', [
          for (final (i, s) in steps.indexed) stepRow(i, s),
          tap(row('Add a step', trailing: const Icon(CupertinoIcons.plus, size: 18, color: kBlue)), () {
            setState(() => steps.add(Step(StepKind.open)));
            saveSteps();
          }),
        ]),
        Align(alignment: Alignment.centerLeft, child: button('Delete workflow', () => unpin(p), danger: true)),
      ]);

  Widget stepRow(int i, Step s) {
    final hintText = switch (s.kind) { StepKind.open => 'An app, file, folder or link', StepKind.run => r'A command, like  code D:\Projects', StepKind.wait => 'Seconds' };
    return Padding(
      padding: const EdgeInsets.fromLTRB(16, 10, 16, 10),
      child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        Row(children: [
          SizedBox(width: 22, child: Text('${i + 1}', style: ts(15, c: kMuted, tabular: true))),
          CupertinoSlidingSegmentedControl<StepKind>(
            groupValue: s.kind,
            backgroundColor: kControl,
            thumbColor: kRaised,
            children: {
              for (final (k, n) in [(StepKind.open, 'Open'), (StepKind.run, 'Run'), (StepKind.wait, 'Wait')])
                k: Padding(padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 3), child: Text(n, style: ts(13))),
            },
            onValueChanged: (k) {
              setState(() => s.kind = k!);
              saveSteps();
            },
          ),
          const Spacer(),
          iconButton(CupertinoIcons.chevron_up, 'Move up', i == 0 ? null : () => moveStep(i, i - 1)),
          iconButton(CupertinoIcons.chevron_down, 'Move down', i == steps.length - 1 ? null : () => moveStep(i, i + 1)),
          iconButton(CupertinoIcons.xmark, 'Remove this step', () {
            setState(() => steps.removeAt(i));
            saveSteps();
          }),
        ]),
        const SizedBox(height: 8),
        Row(children: [
          const SizedBox(width: 22),
          Expanded(child: input(s.value, (x) {
            s.value = x;
            saveSteps();
          }, key: 'step $flow $i ${s.kind}', hint: hintText, number: s.kind == StepKind.wait)),
          if (s.kind == StepKind.open) ...[
            const SizedBox(width: 8),
            button('Browse…', () {
              final f = pickFile('Choose what this step opens', [('Anything', '*.*')], shortcuts: true);
              if (f == null) return;
              setState(() => s.value = f);
              saveSteps();
            }),
          ],
        ]),
        if (s.kind == StepKind.open) ...[
          const SizedBox(height: 8),
          Row(children: [
            const SizedBox(width: 22),
            Expanded(child: input(s.args, (x) {
              s.args = x;
              saveSteps();
            }, key: 'args $flow $i', hint: 'Arguments, if it needs any')),
          ]),
        ],
      ]),
    );
  }

  void moveStep(int a, int b) {
    setState(() => steps.insert(b, steps.removeAt(a)));
    saveSteps();
  }

  // ---------------------------------------------------------------- the parts
  /// Two columns of groups, or one when the window is narrow.
  Widget columns(List<Widget> left, List<Widget> right) => LayoutBuilder(
        builder: (c, box) => CupertinoScrollbar(
          child: SingleChildScrollView(
            padding: const EdgeInsets.fromLTRB(16, 0, 16, 20),
            child: box.maxWidth >= 900
                ? Row(crossAxisAlignment: CrossAxisAlignment.start, children: [
                    Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: left)),
                    const SizedBox(width: 20),
                    Expanded(child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: right)),
                  ])
                : Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [...left, ...right]),
          ),
        ),
      );

  Widget group(String title, List<Widget> rows) => Padding(
        padding: const EdgeInsets.only(bottom: 22),
        child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          Padding(padding: const EdgeInsets.fromLTRB(4, 0, 4, 8), child: Text(title, style: ts(17, w: FontWeight.w500), overflow: TextOverflow.ellipsis)),
          Container(
            clipBehavior: Clip.antiAlias,
            decoration: BoxDecoration(color: kPanel, borderRadius: BorderRadius.circular(12)),
            child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
              for (final (i, r) in rows.indexed) ...[if (i > 0) const Padding(padding: EdgeInsets.only(left: 16), child: SizedBox(height: .8, child: ColoredBox(color: kLine))), r],
            ]),
          ),
        ]),
      );

  // wide: the sub-line runs the full width under the control (for controls that leave the title little room)
  Widget row(String title, {String? sub, Widget? trailing, bool enabled = true, bool wide = false}) => Opacity(
        opacity: enabled ? 1 : .45,
        child: IgnorePointer(
          ignoring: !enabled,
          child: ConstrainedBox(
            constraints: const BoxConstraints(minHeight: 50),
            child: Padding(
              padding: const EdgeInsets.fromLTRB(16, 9, 14, 9),
              child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, mainAxisSize: MainAxisSize.min, children: [
                Row(children: [
                  Expanded(
                    child: Column(crossAxisAlignment: CrossAxisAlignment.start, mainAxisSize: MainAxisSize.min, children: [
                      Text(title, style: ts(15)),
                      if (sub != null && !wide) Padding(padding: const EdgeInsets.only(top: 2), child: Text(sub, style: ts(13, c: kMuted), maxLines: 2, overflow: TextOverflow.ellipsis)),
                    ]),
                  ),
                  if (trailing != null) ...[const SizedBox(width: 16), trailing],
                ]),
                if (sub != null && wide) Padding(padding: const EdgeInsets.only(top: 6), child: Text(sub, style: ts(13, c: kMuted))),
              ]),
            ),
          ),
        ),
      );

  /// Something to click (and to reach with Tab and press with Enter or Space).
  Widget tap(Widget child, VoidCallback onTap, {bool selected = false, bool fill = false}) => _Tappable(onTap: onTap, selected: selected, fill: fill, child: child);

  Widget seg(String k, List<String> names) => CupertinoSlidingSegmentedControl<int>(
        groupValue: v[k],
        backgroundColor: kControl,
        thumbColor: kRaised,
        children: {for (final (i, n) in names.indexed) i: Padding(padding: const EdgeInsets.symmetric(horizontal: 9, vertical: 3), child: Text(n, style: ts(13)))},
        onValueChanged: (x) => put(k, x!),
      );

  Widget toggle(String k) => CupertinoSwitch(value: v[k] == 1, activeTrackColor: kGreen, onChanged: (b) => put(k, b ? 1 : 0));

  Widget slider(String k, String unit, {int step = 1, int? max, String? zero}) {
    final s = kSettings[k]!, hi = (max ?? s.max).toDouble(), now = (drag[k] ?? v[k]!.toDouble()).clamp(s.min.toDouble(), hi);
    return Row(mainAxisSize: MainAxisSize.min, children: [
      SizedBox(
        width: 180,
        height: 30,
        child: CupertinoSlider(
          value: now,
          min: s.min.toDouble(),
          max: hi,
          divisions: ((hi - s.min) / step).round(),
          activeColor: kBlue,
          onChanged: (x) => setState(() => drag[k] = x),
          onChangeEnd: (x) {
            drag.remove(k);
            put(k, x.round());
          },
        ),
      ),
      SizedBox(width: 58, child: Text(zero != null && now.round() == 0 ? zero : '${now.round()}$unit', textAlign: TextAlign.right, style: ts(15, c: kMuted, tabular: true))),
    ]);
  }

  Widget button(String label, VoidCallback onTap, {bool danger = false}) => CupertinoButton(
        sizeStyle: CupertinoButtonSize.small,
        color: kControl,
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
        borderRadius: BorderRadius.circular(8),
        onPressed: onTap,
        child: Text(label, style: ts(13, w: FontWeight.w500, c: danger ? kRed : kInk)),
      );

  Widget iconButton(IconData i, String label, VoidCallback? onTap) => Semantics(
        label: label,
        button: true,
        child: CupertinoButton(padding: const EdgeInsets.all(6), minimumSize: const Size.square(32), onPressed: onTap, child: Icon(i, size: 17, color: onTap == null ? kRaised : kMuted)),
      );

  Widget input(String text, ValueChanged<String> onChanged, {required String key, String? hint, bool number = false}) => _Field(
        key: ValueKey(key),
        text: text,
        onChanged: onChanged,
        hint: hint,
        number: number,
      );

  // a name and a text box on one line; pins are written when typing stops
  Widget field(String title, String text, ValueChanged<String> onChanged, {required String key, String? hint}) => row(title,
      trailing: SizedBox(
          width: 300,
          child: input(text, (x) {
            onChanged(x);
            savePins(now: false);
          }, key: key, hint: hint)));

  Widget icon(Pin p, double size) {
    final f = icons[p.look];
    return SizedBox.square(
      dimension: size,
      child: f != null
          ? Image.file(f, filterQuality: FilterQuality.medium)
          : DecoratedBox( // until the dock's picture arrives; a workflow's own is a bolt on indigo, as on the dock
              decoration: BoxDecoration(color: p.workflow && p.icon.isEmpty ? const Color(0xFF5E5CE6) : kRaised, borderRadius: BorderRadius.circular(size * .22)),
              child: p.workflow && p.icon.isEmpty ? Icon(CupertinoIcons.bolt_fill, size: size * .55, color: kInk) : null,
            ),
    );
  }

  Widget hint(String text) => Padding(padding: const EdgeInsets.only(top: 40), child: Center(child: Text(text, style: ts(15, c: kMuted), textAlign: TextAlign.center)));

  /// A titled panel with a scrolling list (reorderable when onReorder is given).
  Widget listPanel({
    required String title,
    required List<Widget> actions,
    required String empty,
    required List<Pin> items,
    required Widget Function(Pin) itemBuilder,
    void Function(int, int)? onReorder,
    Widget? footer,
  }) =>
      Container(
        clipBehavior: Clip.antiAlias,
        decoration: BoxDecoration(color: kPanel, borderRadius: BorderRadius.circular(12)),
        child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 12, 10, 10),
            child: Row(children: [
              Expanded(child: Text(title, style: ts(17, w: FontWeight.w500), overflow: TextOverflow.ellipsis)),
              for (final a in actions) ...[const SizedBox(width: 6), a],
            ]),
          ),
          const SizedBox(height: .8, child: ColoredBox(color: kLine)),
          Expanded(
            child: items.isEmpty
                ? Padding(padding: const EdgeInsets.all(20), child: Text(empty, style: ts(14, c: kMuted)))
                : CupertinoScrollbar(
                    child: onReorder == null
                        ? ListView(padding: const EdgeInsets.all(6), children: [for (final p in items) itemBuilder(p)])
                        : ReorderableList(
                            padding: const EdgeInsets.all(6),
                            itemCount: items.length,
                            onReorderItem: onReorder, // (the new place already allows for the one taken out)
                            proxyDecorator: (child, _, _) => DecoratedBox(decoration: BoxDecoration(color: kRaised, borderRadius: BorderRadius.circular(8)), child: child),
                            itemBuilder: (c, i) => Row(key: ObjectKey(items[i]), children: [
                              Expanded(child: itemBuilder(items[i])),
                              ReorderableDragStartListener(
                                index: i,
                                child: const MouseRegion(
                                    cursor: SystemMouseCursors.grab, child: Padding(padding: EdgeInsets.all(10), child: Icon(CupertinoIcons.line_horizontal_3, size: 16, color: kMuted))),
                              ),
                            ]),
                          ),
                  ),
          ),
          if (footer != null) ...[const SizedBox(height: .8, child: ColoredBox(color: kLine)), footer],
        ]),
      );
}

/// What a pin opens, said briefly: the file's name, a link's site, a Store app.
String describe(String target) {
  final t = target.toLowerCase();
  if (t.startsWith('shell:appsfolder')) return 'Store app';
  final u = Uri.tryParse(target);
  if (u != null && (u.scheme == 'http' || u.scheme == 'https')) return u.host;
  final i = target.lastIndexOf(RegExp(r'[\\/]'));
  return i >= 0 && i < target.length - 1 ? target.substring(i + 1) : target;
}

/// A text box that keeps its own text while it's being typed in (rebuilding the page doesn't reset it).
class _Field extends StatefulWidget {
  const _Field({super.key, required this.text, required this.onChanged, this.hint, this.number = false});
  final String text;
  final ValueChanged<String> onChanged;
  final String? hint;
  final bool number;

  @override
  State<_Field> createState() => _FieldState();
}

class _FieldState extends State<_Field> {
  late final c = TextEditingController(text: widget.text);

  @override
  void dispose() {
    c.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => CupertinoTextField(
        controller: c,
        placeholder: widget.hint,
        onChanged: widget.onChanged,
        style: ts(15),
        placeholderStyle: ts(15, c: kHint),
        cursorColor: kBlue,
        keyboardType: widget.number ? TextInputType.number : null,
        inputFormatters: widget.number ? [FilteringTextInputFormatter.allow(RegExp(r'[0-9.]'))] : null,
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 8),
        decoration: BoxDecoration(color: kControl, borderRadius: BorderRadius.circular(8)),
      );
}

class _Tappable extends StatefulWidget {
  const _Tappable({required this.child, required this.onTap, this.selected = false, this.fill = false});
  final Widget child;
  final VoidCallback onTap;
  final bool selected, fill; // fill: a selected row is filled blue (lists); otherwise only its check mark says so

  @override
  State<_Tappable> createState() => _TappableState();
}

class _TappableState extends State<_Tappable> {
  bool hover = false, focus = false;

  @override
  Widget build(BuildContext context) => FocusableActionDetector(
        onShowHoverHighlight: (h) => setState(() => hover = h),
        onShowFocusHighlight: (f) => setState(() => focus = f),
        mouseCursor: SystemMouseCursors.click,
        actions: {ActivateIntent: CallbackAction<ActivateIntent>(onInvoke: (_) => widget.onTap())},
        child: GestureDetector(
          behavior: HitTestBehavior.opaque,
          onTap: widget.onTap,
          child: AnimatedContainer(
            duration: const Duration(milliseconds: 90),
            decoration: BoxDecoration(
              color: widget.fill && widget.selected ? kDeepBlue : hover ? const Color(0x0FFFFFFF) : const Color(0x00000000),
              borderRadius: BorderRadius.circular(widget.fill ? 8 : 0),
              border: focus ? Border.all(color: kBlue, width: 2) : null,
            ),
            child: widget.child,
          ),
        ),
      );
}
