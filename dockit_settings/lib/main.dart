// DockIt's settings window. On Windows the dock reads these from HKCU\Software\DockIt and picks up a change at once;
// elsewhere (no dock there yet) they are kept in a small file.
import 'dart:async';
import 'dart:convert';
import 'dart:ffi';
import 'dart:io';

import 'package:ffi/ffi.dart';
import 'package:flutter/cupertino.dart';
import 'package:flutter/foundation.dart';

// ---------------------------------------------------------------- the settings: the same table as kCfg in dockit/core.h
class Setting {
  const Setting(this.def, this.min, this.max);
  final int def, min, max;
}

const kSettings = <String, Setting>{
  'Edge': Setting(0, 0, 3),
  'Align': Setting(1, 0, 2),
  'Hide': Setting(0, 0, 3),
  'IconSize': Setting(36, 20, 96),
  'Gap': Setting(8, 0, 32),
  'Offset': Setting(8, 0, 64),
  'Opacity': Setting(90, 5, 100),
  'Theme': Setting(0, 0, 4),
  'Hover': Setting(1, 0, 3),
  'Magnify': Setting(160, 110, 250),
  'Launch': Setting(1, 0, 2),
  'RemovePuff': Setting(1, 0, 1),
  'Labels': Setting(1, 0, 1),
  'Shadows': Setting(1, 0, 1),
  'Dots': Setting(1, 0, 1),
  'Locked': Setting(0, 0, 1),
  'Screens': Setting(0, 0, 1),
  'Hotkey': Setting(1, 0, 1),
  'EdgePush': Setting(1, 0, 1),
  'Tray': Setting(1, 0, 1),
  'Stretch': Setting(1, 0, 1),
  'Margin': Setting(19, 0, 400),
  'Reflection': Setting(0, 0, 100),
};

/// Every setting from what is stored: a missing or out-of-range value is the default, as in the dock.
Map<String, int> withDefaults(Map<String, int> stored) => {
      for (final e in kSettings.entries)
        e.key: switch (stored[e.key]) {
          final int v when v >= e.value.min && v <= e.value.max => v,
          _ => e.value.def,
        },
    };

// ---------------------------------------------------------------- where they are kept
abstract class Store {
  Map<String, int> read();
  void write(String key, int value);
  bool? get boot;   // starts with Windows; null where that isn't this window's to change
  set boot(bool? on);
}

// DockIt.exe sits one folder up: ...\DockIt\DockItSettings\DockItSettings.exe
final String dockExe = '${File(Platform.resolvedExecutable).parent.parent.path}${Platform.pathSeparator}DockIt.exe';

const _hkcu = -2147483647;   // HKEY_CURRENT_USER, sign-extended as Windows has it
const _key = r'Software\DockIt', _run = r'Software\Microsoft\Windows\CurrentVersion\Run';

class RegistryStore implements Store {
  late final _adv = DynamicLibrary.open('advapi32.dll');
  late final _get = _adv.lookupFunction<Int32 Function(IntPtr, Pointer<Utf16>, Pointer<Utf16>, Uint32, Pointer<Uint32>, Pointer<Void>, Pointer<Uint32>),
      int Function(int, Pointer<Utf16>, Pointer<Utf16>, int, Pointer<Uint32>, Pointer<Void>, Pointer<Uint32>)>('RegGetValueW');
  late final _set = _adv.lookupFunction<Int32 Function(IntPtr, Pointer<Utf16>, Pointer<Utf16>, Uint32, Pointer<Void>, Uint32),
      int Function(int, Pointer<Utf16>, Pointer<Utf16>, int, Pointer<Void>, int)>('RegSetKeyValueW');
  late final _del = _adv.lookupFunction<Int32 Function(IntPtr, Pointer<Utf16>, Pointer<Utf16>), int Function(int, Pointer<Utf16>, Pointer<Utf16>)>('RegDeleteKeyValueW');

  int? _dword(String name) => using((a) {
        final v = a<Uint32>(), n = a<Uint32>()..value = 4;
        return _get(_hkcu, _key.toNativeUtf16(allocator: a), name.toNativeUtf16(allocator: a), 0x10 /* RRF_RT_REG_DWORD */, nullptr, v.cast(), n) == 0 ? v.value : null;
      });

  @override
  Map<String, int> read() => {for (final k in kSettings.keys) k: ?_dword(k)};

  @override
  void write(String key, int value) => using((a) {
        final v = a<Uint32>()..value = value;
        _set(_hkcu, _key.toNativeUtf16(allocator: a), key.toNativeUtf16(allocator: a), 4 /* REG_DWORD */, v.cast(), 4);
      });

  // With UtilMax, UtilMax starts the dock: then it isn't this window's switch.
  bool get _partOfUtilMax => File('${File(dockExe).parent.path}\\UtilMax.exe').existsSync();

  @override
  bool? get boot => _partOfUtilMax
      ? null
      : using((a) => _get(_hkcu, _run.toNativeUtf16(allocator: a), 'DockIt'.toNativeUtf16(allocator: a), 0xFFFF /* RRF_RT_ANY */, nullptr, nullptr, a<Uint32>()) == 0);

  @override
  set boot(bool? on) => using((a) {
        final run = _run.toNativeUtf16(allocator: a), name = 'DockIt'.toNativeUtf16(allocator: a), cmd = '"$dockExe"';
        if (on == true) {
          _set(_hkcu, run, name, 1 /* REG_SZ */, cmd.toNativeUtf16(allocator: a).cast(), (cmd.length + 1) * 2);
        } else {
          _del(_hkcu, run, name);
        }
      });
}

class FileStore implements Store {
  final file = File('${Platform.environment['HOME'] ?? Directory.current.path}/.config/dockit/settings.json');

  @override
  Map<String, int> read() {
    try {
      return Map<String, int>.from(jsonDecode(file.readAsStringSync()) as Map);
    } catch (_) {
      return {};
    }
  }

  @override
  void write(String key, int value) {
    final m = read()..[key] = value;
    file.parent.createSync(recursive: true);
    file.writeAsStringSync(jsonEncode(m));
  }

  @override
  bool? get boot => null;
  @override
  set boot(bool? on) {}
}

// ---------------------------------------------------------------- the window
const kFont = 'SF Pro Display';
const kMuted = Color(0xFF8E8E93);

void main() => runApp(const SettingsApp());

class SettingsApp extends StatelessWidget {
  const SettingsApp({super.key});

  @override
  Widget build(BuildContext context) => const CupertinoApp(
        title: 'DockIt settings',
        debugShowCheckedModeBanner: false,
        theme: CupertinoThemeData(
          brightness: Brightness.dark,
          primaryColor: CupertinoColors.systemBlue,
          scaffoldBackgroundColor: CupertinoColors.black,
          textTheme: CupertinoTextThemeData(textStyle: TextStyle(fontFamily: kFont, fontSize: 15, color: CupertinoColors.white, letterSpacing: 0)),
        ),
        home: SettingsPage(),
      );
}

class SettingsPage extends StatefulWidget {
  const SettingsPage({super.key});

  @override
  State<SettingsPage> createState() => _SettingsPageState();
}

class _SettingsPageState extends State<SettingsPage> {
  final Store store = Platform.isWindows ? RegistryStore() : FileStore();
  late Map<String, int> v = withDefaults(store.read());
  late bool? boot = store.boot;
  final drag = <String, double>{};   // a slider while it is being dragged: written when let go
  Timer? poll;

  @override
  void initState() {
    super.initState();
    // the dock's own menu can change them too while this is open
    poll = Timer.periodic(const Duration(seconds: 2), (_) {
      final n = withDefaults(store.read()), b = store.boot;
      if (!mapEquals(n, v) || b != boot) setState(() => (v = n, boot = b));
    });
  }

  @override
  void dispose() {
    poll?.cancel();
    super.dispose();
  }

  void put(String k, int x) {
    setState(() => v[k] = x);
    store.write(k, x);
  }

  bool get hasDock => Platform.isWindows && File(dockExe).existsSync();
  void dock(List<String> args) => Process.start(dockExe, args, mode: ProcessStartMode.detached);

  @override
  Widget build(BuildContext context) => CupertinoPageScaffold(
        child: CupertinoScrollbar(
          child: ListView(
            padding: const EdgeInsets.symmetric(vertical: 24),
            children: [
              Center(
                child: ConstrainedBox(
                  constraints: const BoxConstraints(maxWidth: 640),
                  child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
                    header(),
                    section('Position', [
                      choice('Edge of the screen', 'Edge', ['Bottom', 'Top', 'Left', 'Right']),
                      toggle('Fill the width', 'Stretch', sub: 'The bar runs from side to side, icons evenly spread'),
                      if (v['Stretch'] == 1) slider('Space at the sides', 'Margin', ' px') else choice('Align', 'Align', ['Start', 'Centre', 'End']),
                      choice('Show on', 'Screens', ['Every screen', 'Main screen only']),
                      slider('Distance from the edge', 'Offset', ' px'),
                    ]),
                    section('Hide the dock', [
                      for (final (i, t) in ['When an app fills the screen', 'Always: push the edge to show it', 'Never', 'Never, and windows stop above it'].indexed)
                        CupertinoListTile(
                          title: Text(t),
                          trailing: v['Hide'] == i ? const Icon(CupertinoIcons.check_mark, color: CupertinoColors.systemBlue, size: 20) : null,
                          onTap: () => put('Hide', i),
                        ),
                    ]),
                    section('Bring it back', [
                      toggle('Push the mouse against the edge', 'EdgePush'),
                      toggle('Ctrl+Alt+Space', 'Hotkey'),
                    ]),
                    section('Look', [
                      choice('Theme', 'Theme', ['Night', 'Light', 'Clear', 'Pulse', 'Accent']),
                      slider('How solid the bar is', 'Opacity', ' %', step: 5),
                      slider('Icon size', 'IconSize', ' px', step: 2),
                      slider(v['Stretch'] == 1 ? 'Least space between icons' : 'Space between icons', 'Gap', ' px'),
                      slider('Reflection', 'Reflection', ' %', step: 5),
                      toggle('Show names', 'Labels'),
                      toggle('Dot under open apps', 'Dots'),
                      toggle('Icon shadows', 'Shadows'),
                    ]),
                    section('Animation', [
                      choice('When I point at an app', 'Hover', ['Nothing', 'Magnify', 'Bounce', 'Glow']),
                      if (v['Hover'] == 1) slider('Size when pointed at', 'Magnify', ' %', step: 10),
                      choice('When I open an app', 'Launch', ['Nothing', 'Bounce', 'Ripple']),
                      toggle('Puff when I unpin', 'RemovePuff'),
                    ]),
                    section('General', [
                      toggle('Lock the pins', 'Locked', sub: 'No pinning, moving or unpinning by dragging'),
                      toggle('Icon in the system tray', 'Tray'),
                      if (boot != null)
                        CupertinoListTile(
                          title: const Text('Start with Windows'),
                          trailing: CupertinoSwitch(value: boot!, onChanged: (b) => setState(() => store.boot = boot = b)),
                        ),
                    ]),
                  ]),
                ),
              ),
            ],
          ),
        ),
      );

  Widget header() => Padding(
        padding: const EdgeInsets.fromLTRB(20, 8, 20, 4),
        child: Row(children: [
          const Expanded(
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text('DockIt', style: TextStyle(fontFamily: kFont, fontSize: 30, fontWeight: FontWeight.w700, color: CupertinoColors.white)),
              SizedBox(height: 2),
              Text('Changes show on the dock straight away.', style: TextStyle(fontFamily: kFont, fontSize: 14, color: kMuted)),
            ]),
          ),
          if (hasDock) ...[
            CupertinoButton.tinted(sizeStyle: CupertinoButtonSize.small, onPressed: () => dock([]), child: const Text('Show the dock')),
            const SizedBox(width: 8),
            CupertinoButton(sizeStyle: CupertinoButtonSize.small, onPressed: () => dock(['--quit']), child: const Text('Turn off', style: TextStyle(color: CupertinoColors.systemRed))),
          ],
        ]),
      );

  Widget section(String title, List<Widget> rows) => CupertinoListSection.insetGrouped(
        header: Text(title.toUpperCase(), style: const TextStyle(fontFamily: kFont, fontSize: 12, color: kMuted, letterSpacing: .4)),
        backgroundColor: CupertinoColors.black,
        decoration: BoxDecoration(color: const Color(0xFF1C1C1E), borderRadius: BorderRadius.circular(12)),
        children: rows,
      );

  // a label above a control that takes the whole row
  Widget row(String title, Widget control, {String? value}) => Padding(
        padding: const EdgeInsets.fromLTRB(16, 12, 16, 12),
        child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          Row(children: [Expanded(child: Text(title)), if (value != null) Text(value, style: const TextStyle(fontFamily: kFont, color: kMuted))]),
          const SizedBox(height: 10),
          control,
        ]),
      );

  Widget choice(String title, String k, List<String> names) => row(
        title,
        CupertinoSlidingSegmentedControl<int>(
          groupValue: v[k],
          children: {for (final (i, n) in names.indexed) i: Padding(padding: const EdgeInsets.symmetric(vertical: 4), child: Text(n, style: const TextStyle(fontSize: 13)))},
          onValueChanged: (x) => put(k, x!),
        ),
      );

  Widget slider(String title, String k, String unit, {int step = 1}) {
    final s = kSettings[k]!, now = drag[k] ?? v[k]!.toDouble();
    return row(
      title,
      CupertinoSlider(
        value: now.clamp(s.min.toDouble(), s.max.toDouble()),
        min: s.min.toDouble(),
        max: s.max.toDouble(),
        divisions: (s.max - s.min) ~/ step,
        onChanged: (x) => setState(() => drag[k] = x),
        onChangeEnd: (x) {
          drag.remove(k);
          put(k, x.round());
        },
      ),
      value: '${now.round()}$unit',
    );
  }

  Widget toggle(String title, String k, {String? sub}) => CupertinoListTile(
        title: Text(title),
        subtitle: sub == null ? null : Text(sub, style: const TextStyle(fontFamily: kFont, fontSize: 12, color: kMuted)),
        trailing: CupertinoSwitch(value: v[k] == 1, onChanged: (b) => put(k, b ? 1 : 0)),
      );
}
