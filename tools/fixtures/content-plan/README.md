# Content-plan integration fixtures

These checked-in slot-data samples exercise the native parser in [test-content-plan.cpp](../../test-content-plan.cpp). The [parity harness](../../test-content-plan-parity.py) generates fresh cases with the paired Archipelago world and compares admission and rejection decisions.

`baseline.json` and `starts-extras.json` share placement and differ in item counts and starts. Other cases cover explicit pad rules, package admission, mode and check identity, cups, bosses, Wumpa logic and spoiler items. Several package pins are synthetic. Cases that assert old room compatibility should stay frozen when the current generator changes.
