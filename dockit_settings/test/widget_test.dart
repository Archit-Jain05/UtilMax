import 'dart:io';

import 'package:dockit_settings/main.dart';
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
}
