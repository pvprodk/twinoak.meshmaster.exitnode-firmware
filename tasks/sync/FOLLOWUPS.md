# Sync — follow-ups

Review findings of the tasks under `tasks/sync/`. Only the reviewer ticks an item.

## Review of sync-01 (17 December, from the report; the code was not read)

MeshCore `companion-v1.19.0`. Merged as #95 on 11 December after 106 minutes, released
as 0.7.13 on 16 December.

- **The pin moved from `81dbae59` to `a2921870`.** Upstream moved its companion UI and
  made every variant include a `UITask`. This firmware draws its own screen, so the
  answer is an empty one (`src/mesh/ui-flavour/UITask.h`) and a guard that fails the
  build if MeshCore ever expects the application to own one
  (`tools/pio/meshcore_ui_flavour.py`). RadioLib went to 7.8.1 because upstream's did.
- **Nine upstream commits were answered** in citations, the host fake and
  `docs/upstream.md`. The four questions a bump must answer are all no: no method of
  `IMesh` moved, the two caps did not move, the fixtures' manifest did not move, no API
  of the library changed.
- **CI caught one thing the session missed:** the release fixture is generated from the
  pin, and `tools/release/test_release.py` is a step of CI and not of
  `pio test -e native`. Regenerated; said in the report.
- **On boards since 16 December:** Risskov, Aarhus C, Grindsted and the Sunds M7 run it,
  and `status` says `companion-v1.19.0 (a2921870)`. Risskov ran 138 jobs in twelve hours
  on it. That answers the report's first two *not verified* items for a V3 and an M7. No
  V4 has run it: Kibæk and Hover are on 0.7.12.
- **What it cost in memory:** 160 bytes of static RAM on a V3 (phase 1.32, task 92).
- [ ] **[Thomas] The screen of a Heltec** after the empty `UITask`: nobody has said it
  draws as before.
- [ ] **[later, for the airtime] Upstream's repeaters can push telemetry now**
  (`7df63ae2`: `REQ_TYPE_SUBSCRIBE` and `REQ_TYPE_UNSUBSCRIBE`). A repeater that sends
  what MeshMaster asks for every hour would be fewer transactions. Nothing here uses it,
  and nobody has read what a subscription costs.
- [ ] **[later] Upstream's repeaters have a second, read-only password** (`50b7dd73`). The
  fake models one. MeshMaster's guest class is where it would matter.
- [ ] **[open] The M7 still publishes frames that are not frames,** on 0.7.13 (its owner,
  16 December), though this sync brought upstream's drop of a frame whose header says no
  CRC (`c79500e6`). Read on 16 December in MeshCore at this pin: the LR1110's workaround
  after a header error, and `isReceiving()`, which clears the flag that workaround needs;
  and this firmware's `agc.reset.interval` of 4 seconds, where upstream's is 0. Asked of
  the owner: that key at 0 for a day, and a few of the bad frames as hex.
