// Everything DockIt Settings reads and writes: the dock's settings, its pins and workflows, and the dock program itself.
// On Windows through the Win32 API (dart:ffi only: Flutter plugins with native code don't build here, see README).
import 'dart:convert';
import 'dart:ffi';
import 'dart:io';

import 'package:ffi/ffi.dart';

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
  'Snap': Setting(1, 0, 1),
};

/// Every setting from what is stored: a missing or out-of-range value is the default, as in the dock.
Map<String, int> withDefaults(Map<String, int> stored) => {
      for (final e in kSettings.entries)
        e.key: switch (stored[e.key]) {
          final int v when v >= e.value.min && v <= e.value.max => v,
          _ => e.value.def,
        },
    };

// ---------------------------------------------------------------- Win32
const _hkcu = -2147483647; // HKEY_CURRENT_USER, sign-extended as Windows has it
const _key = r'Software\DockIt', _run = r'Software\Microsoft\Windows\CurrentVersion\Run';
const wmAppPins = 0x8000 + 5; // WM_APP_PINS in dockit/core.h: "pins.tsv changed, read it again"

final _adv = DynamicLibrary.open('advapi32.dll');
final _getValue = _adv.lookupFunction<Int32 Function(IntPtr, Pointer<Utf16>, Pointer<Utf16>, Uint32, Pointer<Uint32>, Pointer<Void>, Pointer<Uint32>),
    int Function(int, Pointer<Utf16>, Pointer<Utf16>, int, Pointer<Uint32>, Pointer<Void>, Pointer<Uint32>)>('RegGetValueW');
final _setValue = _adv.lookupFunction<Int32 Function(IntPtr, Pointer<Utf16>, Pointer<Utf16>, Uint32, Pointer<Void>, Uint32),
    int Function(int, Pointer<Utf16>, Pointer<Utf16>, int, Pointer<Void>, int)>('RegSetKeyValueW');
final _deleteValue =
    _adv.lookupFunction<Int32 Function(IntPtr, Pointer<Utf16>, Pointer<Utf16>), int Function(int, Pointer<Utf16>, Pointer<Utf16>)>('RegDeleteKeyValueW');
final _user = DynamicLibrary.open('user32.dll');
final _findWindow = _user.lookupFunction<IntPtr Function(Pointer<Utf16>, Pointer<Utf16>), int Function(Pointer<Utf16>, Pointer<Utf16>)>('FindWindowW');
final _postMessage = _user.lookupFunction<Int32 Function(IntPtr, Uint32, IntPtr, IntPtr), int Function(int, int, int, int)>('PostMessageW');
final _metrics = _user.lookupFunction<Int32 Function(Int32), int Function(int)>('GetSystemMetrics');
final _dpi = _user.lookupFunction<Uint32 Function(), int Function()>('GetDpiForSystem');

int? regDword(String key, String name) => using((a) {
      final v = a<Uint32>(), n = a<Uint32>()..value = 4;
      return _getValue(_hkcu, key.toNativeUtf16(allocator: a), name.toNativeUtf16(allocator: a), 0x10 /* RRF_RT_REG_DWORD */, nullptr, v.cast(), n) == 0 ? v.value : null;
    });

String? regString(String key, String name) => using((a) {
      final k = key.toNativeUtf16(allocator: a), v = name.toNativeUtf16(allocator: a), n = a<Uint32>();
      if (_getValue(_hkcu, k, v, 0x2 | 0x4 /* REG_SZ, EXPAND_SZ */, nullptr, nullptr, n) != 0 || n.value < 4) return null;
      final buf = a<Uint16>(n.value ~/ 2 + 1);
      return _getValue(_hkcu, k, v, 0x2 | 0x4, nullptr, buf.cast(), n) == 0 ? buf.cast<Utf16>().toDartString() : null;
    });

int findWindow(String cls) => using((a) => _findWindow(cls.toNativeUtf16(allocator: a), nullptr));

/// The main screen in pixels, and its scaling in %.
({int w, int h, int scale}) mainScreen() => (w: _metrics(0), h: _metrics(1), scale: (_dpi() * 100 / 96).round());

/// "1.2.3" from a program's version resource, or "".
String fileVersion(String exe) => using((a) {
      final ver = DynamicLibrary.open('version.dll');
      final size = ver.lookupFunction<Uint32 Function(Pointer<Utf16>, Pointer<Uint32>), int Function(Pointer<Utf16>, Pointer<Uint32>)>('GetFileVersionInfoSizeW');
      final info = ver.lookupFunction<Int32 Function(Pointer<Utf16>, Uint32, Uint32, Pointer<Void>), int Function(Pointer<Utf16>, int, int, Pointer<Void>)>('GetFileVersionInfoW');
      final query = ver.lookupFunction<Int32 Function(Pointer<Void>, Pointer<Utf16>, Pointer<Pointer<Void>>, Pointer<Uint32>),
          int Function(Pointer<Void>, Pointer<Utf16>, Pointer<Pointer<Void>>, Pointer<Uint32>)>('VerQueryValueW');
      final f = exe.toNativeUtf16(allocator: a), n = size(f, a<Uint32>());
      if (n == 0) return '';
      final buf = a<Uint8>(n), out = a<Pointer<Void>>(), len = a<Uint32>();
      if (info(f, 0, n, buf.cast()) == 0 || query(buf.cast(), r'\'.toNativeUtf16(allocator: a), out, len) == 0) return '';
      final ff = out.value.cast<Uint32>(); // VS_FIXEDFILEINFO: dwFileVersionMS, dwFileVersionLS at [2], [3]
      return '${ff[2] >> 16}.${ff[2] & 0xFFFF}.${ff[3] >> 16}';
    });

final class _OpenFileName extends Struct {
  @Uint32()
  external int size;
  @IntPtr()
  external int owner, instance;
  external Pointer<Utf16> filter, customFilter;
  @Uint32()
  external int maxCustomFilter, filterIndex;
  external Pointer<Utf16> file;
  @Uint32()
  external int maxFile;
  external Pointer<Utf16> fileTitle;
  @Uint32()
  external int maxFileTitle;
  external Pointer<Utf16> initialDir, title;
  @Uint32()
  external int flags;
  @Uint16()
  external int fileOffset, fileExtension;
  external Pointer<Utf16> defExt;
  @IntPtr()
  external int custData;
  external Pointer<Void> hook;
  external Pointer<Utf16> template;
  external Pointer<Void> reserved;
  @Uint32()
  external int reserved2, flagsEx;
}

/// Windows' own Open dialog. filters: [('Programs', '*.exe;*.lnk'), ...]. Null when cancelled.
String? pickFile(String title, List<(String, String)> filters, {bool shortcuts = false}) => using((a) {
      final o = a<_OpenFileName>(), file = a<Uint16>(2048);
      o.ref
        ..size = sizeOf<_OpenFileName>()
        ..owner = findWindow('DockItSettingsWnd')
        ..filter = '${[for (final (n, p) in filters) '$n\u0000$p\u0000'].join()}\u0000'.toNativeUtf16(allocator: a)
        ..file = file.cast()
        ..maxFile = 2048
        ..title = title.toNativeUtf16(allocator: a)
        // OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR, and OFN_NODEREFERENCELINKS so a shortcut comes back as itself
        ..flags = 0x1000 | 0x8 | (shortcuts ? 0x100000 : 0);
      final ok = DynamicLibrary.open('comdlg32.dll').lookupFunction<Int32 Function(Pointer<_OpenFileName>), int Function(Pointer<_OpenFileName>)>('GetOpenFileNameW')(o);
      return ok == 0 ? null : file.cast<Utf16>().toDartString();
    });

// ---------------------------------------------------------------- where the settings are kept
abstract class Store {
  Map<String, int> read();
  void write(String key, int value);
  void reset(); // every setting back to its default
  bool? get boot; // starts with Windows; null where that isn't this window's to change
  set boot(bool? on);
}

class RegistryStore implements Store {
  @override
  Map<String, int> read() => {for (final k in kSettings.keys) k: ?regDword(_key, k)};

  @override
  void write(String key, int value) => using((a) {
        final v = a<Uint32>()..value = value;
        _setValue(_hkcu, _key.toNativeUtf16(allocator: a), key.toNativeUtf16(allocator: a), 4 /* REG_DWORD */, v.cast(), 4);
      });

  @override
  void reset() => using((a) {
        for (final k in kSettings.keys) {
          _deleteValue(_hkcu, _key.toNativeUtf16(allocator: a), k.toNativeUtf16(allocator: a));
        }
      });

  // With UtilMax, UtilMax starts the dock: then it isn't this window's switch.
  @override
  bool? get boot => partOfUtilMax ? null : regString(_run, 'DockIt') != null;

  @override
  set boot(bool? on) => using((a) {
        final run = _run.toNativeUtf16(allocator: a), name = 'DockIt'.toNativeUtf16(allocator: a), cmd = '"$dockExe"';
        if (on == true) {
          _setValue(_hkcu, run, name, 1 /* REG_SZ */, cmd.toNativeUtf16(allocator: a).cast(), (cmd.length + 1) * 2);
        } else {
          _deleteValue(_hkcu, run, name);
        }
      });
}

class FileStore implements Store {
  FileStore([File? f]) : file = f ?? File('${Platform.environment['HOME'] ?? Directory.current.path}/.config/dockit/settings.json');
  final File file;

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
  void reset() {
    if (file.existsSync()) file.deleteSync();
  }

  @override
  bool? get boot => null;
  @override
  set boot(bool? on) {}
}

// ---------------------------------------------------------------- the dock program
/// DockIt.exe sits one folder up: ...\DockIt\DockItSettings\DockItSettings.exe
final String dockDir = File(Platform.resolvedExecutable).parent.parent.path;
final String dockExe = '$dockDir${Platform.pathSeparator}DockIt.exe';
bool get hasDock => Platform.isWindows && File(dockExe).existsSync();
bool get partOfUtilMax => File('$dockDir\\UtilMax.exe').existsSync();
String get dataDir => '${Platform.environment['APPDATA'] ?? Platform.environment['HOME'] ?? '.'}${Platform.pathSeparator}DockIt';

void dock(List<String> args) => Process.start(dockExe, args, mode: ProcessStartMode.detached);
Future<bool> dockWait(List<String> args) async => (await Process.run(dockExe, args)).exitCode == 0;

/// Tells a running dock its pins changed.
void tellDock() {
  if (!Platform.isWindows) return;
  final h = findWindow('DockItCtl');
  if (h != 0) _postMessage(h, wmAppPins, 0, 0);
}

// ---------------------------------------------------------------- pins: %APPDATA%\DockIt\pins.tsv, one per line, tab separated
class Pin {
  Pin({required this.name, required this.target, this.args = '', this.icon = '', this.dir = ''});
  String name, target, args, icon, dir;

  bool get divider => target == '|';
  bool get workflow => target.startsWith('workflow:');
  String get workflowId => target.substring(9);

  /// What a picture exported for it belongs to: the same pin keeps its picture when moved.
  String get look => '$target\t$icon';

  static Pin? parse(String line) {
    final f = line.replaceAll('\r', '').split('\t');
    while (f.length < 5) {
      f.add('');
    }
    return f[1].isEmpty ? null : Pin(name: f[0], target: f[1], args: f[2], icon: f[3], dir: f[4]);
  }

  String line() => [name, target, args, icon, dir].map((s) => s.replaceAll(RegExp(r'[\t\r\n]'), ' ')).join('\t');
}

File get pinsFile => File('$dataDir${Platform.pathSeparator}pins.tsv');

List<Pin> readPins([File? f]) {
  final file = f ?? pinsFile;
  if (!file.existsSync()) return [];
  return [for (final l in utf8.decode(file.readAsBytesSync(), allowMalformed: true).split('\n')) ?Pin.parse(l)];
}

/// Written beside it, then swapped in (never half a file), and the dock told.
void writePins(List<Pin> pins, [File? f]) {
  final file = f ?? pinsFile, tmp = File('${file.path}.new');
  file.parent.createSync(recursive: true);
  tmp.writeAsBytesSync(utf8.encode(pins.map((p) => '${p.line()}\n').join()));
  tmp.renameSync(file.path);
  if (f == null) tellDock();
}

/// A picture of every pin, from the dock (it knows how to get icons out of programs): look -> PNG file.
Future<Map<String, File>> exportIcons(List<Pin> pins) async {
  if (!hasDock) return {};
  final dir = Directory('${Directory.systemTemp.path}\\dockit-icons-${DateTime.now().microsecondsSinceEpoch}');
  await Process.run(dockExe, ['--icons', dir.path, '128']);
  final fresh = readPins(); // the order the files were written in
  return {
    for (final (i, p) in fresh.indexed)
      if (File('${dir.path}\\$i.png').existsSync()) p.look: File('${dir.path}\\$i.png'),
  };
}

/// The dock as it looks right now, drawn by the dock itself on a see-through ground. Null when it can't.
Future<File?> renderPreview(int n) async {
  if (!hasDock) return null;
  final s = mainScreen(), f = File('${Directory.systemTemp.path}\\dockit-preview-$n.png');
  // the pointer near the middle, so the preview shows a pointed-at icon (magnified, with its name) as the dock would
  final r = await Process.run(dockExe, ['--render', f.path, '${s.w}', '${s.h}', '${s.w ~/ 2}', '${s.scale}', 'clear']);
  return r.exitCode == 0 && f.existsSync() ? f : null;
}

/// The desktop picture, for the preview to sit on.
File? wallpaper() {
  if (!Platform.isWindows) return null;
  final p = regString(r'Control Panel\Desktop', 'WallPaper');
  return p != null && p.isNotEmpty && File(p).existsSync() ? File(p) : null;
}

// ---------------------------------------------------------------- workflows: %APPDATA%\DockIt\workflows\<id>.tsv
enum StepKind { open, run, wait }

class Step {
  Step(this.kind, [this.value = '', this.args = '']);
  StepKind kind;
  String value, args;

  static Step? parse(String line) {
    final f = line.replaceAll('\r', '').split('\t');
    final k = StepKind.values.where((k) => k.name == f[0]).firstOrNull;
    return k == null ? null : Step(k, f.length > 1 ? f[1] : '', f.length > 2 ? f[2] : '');
  }

  String line() => [kind.name, value, if (kind == StepKind.open) args].map((s) => s.replaceAll(RegExp(r'[\t\r\n]'), ' ')).join('\t');
}

File workflowFile(String id) => File('$dataDir${Platform.pathSeparator}workflows${Platform.pathSeparator}$id.tsv');

List<Step> readSteps(String id, [File? f]) {
  final file = f ?? workflowFile(id);
  if (!file.existsSync()) return [];
  return [for (final l in utf8.decode(file.readAsBytesSync(), allowMalformed: true).split('\n')) ?Step.parse(l)];
}

void writeSteps(String id, List<Step> steps, [File? f]) {
  final file = f ?? workflowFile(id);
  file.parent.createSync(recursive: true);
  file.writeAsBytesSync(utf8.encode(steps.map((s) => '${s.line()}\n').join()));
}

String newWorkflowId() => 'wf${DateTime.now().millisecondsSinceEpoch.toRadixString(36)}';
