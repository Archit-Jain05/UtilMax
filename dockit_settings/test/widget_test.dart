import 'dart:io';

import 'package:dockit_settings/data.dart';
import 'package:dockit_settings/main.dart' show describe;
import 'package:flutter_test/flutter_test.dart';

void main() {
  test('a missing or out-of-range value is the default', () {
    final v = withDefaults({'IconSize': 48, 'Opacity': 400, 'Edge': -1});
    expect(v['IconSize'], 48);
    expect(v['Opacity'], 90);
    expect(v['Edge'], 0);
    expect(v.length, kSettings.length);
  });

  // The defaults live in two places; this fails when they drift apart.
  test('the same settings as the dock (dockit/core.h)', () {
    final src = File('../dockit/core.h').readAsStringSync();
    const named = {'E_BOTTOM': 0, 'H_DODGE': 0, 'HV_MAGNIFY': 1, 'L_BOUNCE': 1};
    final dock = {
      for (final m in RegExp(r'\{L"(\w+)", &Cfg::\w+, (\w+), (\d+), (\d+)\}').allMatches(src))
        m[1]!: [named[m[2]] ?? int.parse(m[2]!), int.parse(m[3]!), int.parse(m[4]!)],
    };
    expect(dock.keys.toSet(), kSettings.keys.toSet());
    for (final e in kSettings.entries) {
      expect(dock[e.key], [e.value.def, e.value.min, e.value.max], reason: e.key);
    }
  });

  test('pins and workflow steps survive a round trip through their files', () {
    final dir = Directory.systemTemp.createTempSync('dockit-test');
    final pf = File('${dir.path}/pins.tsv'), sf = File('${dir.path}/wf.tsv');
    writePins([
      Pin(name: 'Code', target: r'C:\Apps\Code.exe', args: '--new-window', dir: r'D:\Projects'),
      Pin(name: 'Divider', target: '|'),
      Pin(name: 'Start work\tday', target: 'workflow:wf1'),
    ], pf);
    final p = readPins(pf);
    expect(p.map((x) => x.line()), [
      'Code\tC:\\Apps\\Code.exe\t--new-window\t\tD:\\Projects',
      'Divider\t|\t\t\t',
      'Start work day\tworkflow:wf1\t\t\t', // a tab in a name can't break the file
    ]);
    expect([p[1].divider, p[2].workflow, p[2].workflowId], [true, true, 'wf1']);

    writeSteps('wf1', [Step(StepKind.open, 'https://mail.google.com'), Step(StepKind.run, r'code D:\Projects'), Step(StepKind.wait, '2')], sf);
    expect(sf.readAsStringSync(), 'open\thttps://mail.google.com\t\nrun\tcode D:\\Projects\nwait\t2\n'); // the format DockIt reads
    final s = readSteps('wf1', sf);
    expect(s.map((x) => '${x.kind.name}:${x.value}'), ['open:https://mail.google.com', r'run:code D:\Projects', 'wait:2']);
    dir.deleteSync(recursive: true);
  });

  test('a pin says briefly what it opens', () {
    expect(describe(r'C:\Program Files\Steam\steam.exe'), 'steam.exe');
    expect(describe('https://mail.google.com/mail'), 'mail.google.com');
    expect(describe(r'shell:AppsFolder\Microsoft.WindowsCalculator_8wekyb3d8bbwe!App'), 'Store app');
  });
}
