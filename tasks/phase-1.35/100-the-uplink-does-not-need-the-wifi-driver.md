# 100 — The uplink does not need the WiFi driver

**Depends on:** —
**Spec:** `src/net/WifiLink.cpp` (`begin` ~L45–67 and its `if (wanted_)`; the comment on what a stop leaves allocated ~L68–87; `startDriver` ~L88, `stopDriver` ~L100) and `WifiLink.h`; `src/main.cpp` (`wifi.stop()` before `wifi.begin()` and `eth.begin()` after it, ~L1698–1706; `chooseTheLink` ~L716); `src/net/EthLink.cpp` (`begin` ~L60–100); `src/agent/AgentClient.cpp` (`WiFiClientSecure` ~L253, and every call made on it); `src/net/Clock.cpp`, `src/net/MqttClient.cpp`, the update's fetch; the Arduino core at the pin (2.0.17), `packages/framework-arduinoespressif32/libraries/WiFi/src/WiFiGeneric.cpp` (`_start_network_event_task` and `tcpipInit` ~L554–583, `hostByName`, `wifi_dns_found_callback`, `waitStatusBits`, `setStatusBits`, `mode` ~L1249) and `libraries/WiFiClientSecure/src/ssl_client.cpp` (`start_ssl_client`, where the name is resolved); `.pio/libdeps/thinknode_m7/ESP32-CH390/src/ESP32_CH390.cpp` (its own `esp_netif_init()` and `esp_event_loop_create_default()` ~L426–431, its handlers ~L466–472); `tasks/phase-1.31/reports/91.md`; `test/test_observer` (the `Rails` tests, for the shape of a source check), `test/test_hostname`; `docs/field.md`, `docs/console.md`.
**Size:** one session, short.
**Model:** claude-opus-5

## Goal

Exit node 11, a ThinkNode M7 on PoE, 18 December, its own update log:

```
2026-12-18 22:38:23 switching: 0.7.15+78323df to 0.7.16+f22bb2c, 1533792 bytes, in app1
2026-12-18 22:38:25 proving: on trial for 10 min; a reset ends it and the bootloader undoes it
2026-12-18 22:38:36 rolling-back: restarted during the trial (Panic / exception reset)
2026-12-18 22:38:36 restored: 0.7.15+78323df running
```

Nobody can reach the board with a cable, so there is no word of the panic itself. What
there is, is the code. Since task p1.31-91 a board whose cable carries from boot never
calls `WiFi.mode(WIFI_STA)`, so the Arduino core's `tcpipInit()` never runs and its
network event group is never made. The uplink's `WiFiClientSecure` resolves the server's
name with the core's `hostByName`, whose callback sets a bit on that group. On a board
with no group that is an assert in `xEventGroupSetBits`, at the first heartbeat.

Thomas: *"i'll rather just test a new firmware"*. This task is that firmware. Its test is
the board's own ten minutes of trial, which no session can run.

## Deliverables

1. **The reading, first, at the pinned core.** The report quotes the lines: that
   `wifi_dns_found_callback` sets a bit on the event group with no check, that only
   `_start_network_event_task()` makes the group, that `start_ssl_client` goes through
   `hostByName`, and that nothing in a boot with `wanted_` false runs `tcpipInit()`. If the
   reading holds, deliverable 2 is the cure. If it does not, the report says what a
   cabled M7's boot does differently between `v0.7.15` and `v0.7.16` (nine files of `src`
   and `platformio.ini`) and cures that instead, or stops and says it found nothing.
2. **The core's network events are started at boot on every board,** before anything can
   look a name up, and without the WiFi driver: one call in one place, before
   `eth.begin()`, so that a boot is 0.7.15's with the driver alone left out. Task 91's
   saving stays, and the report says in bytes what this gives back of it.
3. **Everything else the driver's start gave that this firmware uses,** found and listed:
   each call into the core's network layer from the uplink, the update's fetch, the
   clock, the observer and the console, what it needs to exist, and who makes that on a
   board whose driver never starts. Anything on the list that nobody makes is cured here
   too.
4. **A rail,** a source check like the `Rails` tests of `test/test_observer`: the call is
   outside `if (wanted_)`, and `main.cpp` reaches it before `eth.begin()` and before the
   agent's first call. The report shows it red once, with the call moved inside.
5. **A Heltec's boot is what it was:** the calls it makes on the WiFi side, in their
   order, unchanged.
6. A line of `docs/field.md` where the M7's boot is described, and a release note that
   says in plain words that 0.7.16 restarted an M7 on a cable and this one does not.

## Acceptance criteria

- [ ] The report has deliverable 1's lines from the pinned core, each with its file and line.
- [ ] The rail is green, and red with the call inside `if (wanted_)` (the test's name; the red run is in the report).
- [ ] The report has deliverable 3's list, and says of each entry who makes what it needs.
- [ ] No existing test of the WiFi side was edited.
- [ ] The report's *Not verified here* has: an M7 on a cable taking this firmware and passing its trial; `status` on it afterwards, the cable carrying and WiFi off.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Taking task 91 back, or starting the driver at boot and stopping it afterwards.
- The driver coming back after a cable is pulled.
- A panic's reason kept across a restart: the pile's follow-up.
- Pull request 123's change to the radio.
