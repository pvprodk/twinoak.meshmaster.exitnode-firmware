# 91 — WiFi off while the cable carries

**Depends on:** —
**Spec:** `src/net/WifiLink.cpp` (`begin` ~L46–55: station mode and `setSleep(false)` at every boot; `reconfigure` ~L96–113; `stop` ~L122–131: *the station stays in STA mode, so `wifi` can still scan*) and `WifiLink.h`; `src/net/LinkChoice.h` (the whole rule; it is not edited); `src/main.cpp` (`chooseTheLink` ~L547); `src/net/Hostname.h` and `EthLink.h` (the board's one name comes from the station's address); `src/console/Console.h` (`wifi`); `docs/console.md` (`wifi`, and `status`' lines); `sdkconfig.defaults` (`CONFIG_BT_ENABLED=y` ~L417); `test/test_link`, `test/test_hostname`.
**Size:** one short session.
**Model:** claude-opus-5

## Goal

Thomas, 16 December, for the owner of a ThinkNode M7 on a cable with PoE: *"He also
requested that the M7 disables wifi and ble when ethernet is connected, do we already do
that or need an extra task for that?"*

Read at f685212:

- **BLE:** nothing in `src/` or `lib/agent-core` starts it, on any board.
- **WiFi:** it is never joined while the cable carries (`LinkChoice.h`, one interface at a
  time). But the driver is put in station mode at every boot with sleep off, and
  `stop()` only disconnects. So on an M7 whose cable carries, and on one with no
  `wifi.ssid` at all, the WiFi driver is running and joined to nothing.

This task turns the driver off whenever the rule says WiFi is not wanted.

## Deliverables

1. **Off means stopped.** On a board with a cable port (`MESHMASTER_ETH_CH390`) the WiFi
   driver is not started at boot, is started when `LinkChoice` first wants WiFi, and is
   stopped, not merely disconnected, when it no longer does. The report names the call
   the pinned core gives for that and what it leaves allocated.
2. **The rule is untouched.** `LinkChoice.h` and `test/test_link` are not edited: cable
   first, the same two timers, the same fallback.
3. **The board's name does not need the driver.** The station's address is read without
   starting WiFi, the name is the one it was on both links (`test/test_hostname`), and it
   is handed to the station before every start, since `WifiLink.cpp` says the first
   `WiFi.mode(WIFI_STA)` is the one call that takes it.
4. **`wifi` on a board whose driver is off** starts it, scans, prints and stops it again,
   and says in one line that it did.
5. **`status`** says in its WiFi line that it is off because the cable carries, or off
   because no network is set. The words are the task's and go in `docs/console.md`.
6. **A Heltec is what it was.** No line of this runs on a board without a cable port: the
   two images' sizes before and after, in the report.
7. **BLE, in the report only.** Where it was checked that nothing starts the controller on
   any board (this repository, MeshCore at the pin, the core's start-up), and what
   `CONFIG_BT_ENABLED=y` costs in image size and in free heap at rest. It is not changed
   here. Pile 1.32 has since measured it (task 92's report): nothing starts it, and
   having it in the build costs 4 bytes of RAM. The report repeats that and no more.
8. **Docs**: `docs/console.md`, `README.md` (the M7's paragraph), `CHANGELOG.md`.

## Acceptance criteria

- [ ] On the M7's build, behind the seam the link's tests use: no start of the WiFi driver while the cable carries from boot; a start when the cable loses its address past the rule's wait; a stop when it carries again past the hold (the tests' names).
- [ ] `wifi` with the driver off leaves it off (test).
- [ ] `test/test_link` and `test/test_hostname` green and unedited.
- [ ] The two Heltec images are the size they were (the figures).
- [ ] The report's *Not verified here* has: the current an M7 draws on a cable before and after, and its temperature, which need the board.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Any change to which link carries, or a key that chooses.
- Turning Bluetooth out of the build.
- The processor's clock, and anything else about what the M7 draws.
