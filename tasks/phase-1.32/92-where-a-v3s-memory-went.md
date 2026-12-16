# 92 — Where a V3's memory went

**Depends on:** —
**Spec:** `docs/observer.md` (the table ~L348–358: the figures of 2 November on FD9B; *The gate keeps watching* ~L394); `src/observer/Board.h` (the whole comment, `kHeltecV3`); `src/observer/Connection.h` (~L176–222); `src/main.cpp` (`status`' heap line ~L662, and `setup()`); `src/platform/LoopStack.h` (a figure a board says about itself, behind a seam); `platformio.ini` (`[env:heltec_v3]`; MeshCore's flags ~L280–281: `MAX_CONTACTS=350`, `MAX_GROUP_CHANNELS=40`); `sdkconfig.defaults` (WiFi's buffers ~L1243–1257, `CONFIG_BT_ENABLED` ~L417, the loop's stack ~L252, mbedtls ~L1631–1633); `src/agent/AgentClient.cpp` (the static bodies ~L28, ~L492–649); `lib/agent-core/include/agent/ResultBuffer.h` and `LogRing.h`; `tools/check-frames.py` (a rail that reads a build); `tasks/phase-1/reports/01.md` to `06.md` and `tasks/phase-1.8/reports/29.md` (the `RAM:` line of seven builds, 55 104 to 172 348 bytes); `tasks/phase-1.25/reports/78.md` (*The room, and the RAM* ~L103–124: a V3's static RAM from 205 884 to 222 740 at 0.7.9, and its warning ~L223); `tasks/phase-1.25/FOLLOWUPS.md` (~L37) and `tasks/phase-1.28/FOLLOWUPS.md` (~L39), the two open items this task answers; the tags `v0.6.0` (2 November) and `v0.7.12` (MeshCore 1.18).
**Size:** one long session.
**Model:** claude-opus-5

## Goal

Risskov (FD9B, a Heltec V3, 0.7.13 on MeshCore 1.19) lost observer slots twice on
16 December: one closed by the heap guard after a restart (*the call dipped to 13552
free, under the floor of 16384*), and an hour later both backing off with transport
errors while `httpFailures` rose. Its console, half a minute after a power-on:

```
heap      free 38172, min ever 10828, largest block 24564; after the tls call 59144
```

`docs/observer.md` has this same board at 120 392 free with no slot and 19 468 a slot, on
2 November. Two slots should leave about 81 000. It has 39 000, and the boot alone took
it under the floor.

Thomas: *"We need to find a solution for this. We've also updated to meshcore 1.19 in the
meantime, maybe it also uses more memory?"*

Nothing has measured this board's memory since 2 November. What the reports have of a
V3's static RAM: 172 348 bytes in phase 1.8, about that day; 205 884 before task 78 and
222 740 after it, at 0.7.9 on 4 December. So some 50 000 bytes went before MeshCore 1.19
came, and task 78's report warned of its own 16 856 and asked for a reading after an
hour that nobody took. This task finds where the memory went, in bytes, and
leaves two things behind so it is seen the next time: the board says what it had at each
step of its start, and a rail fails the build that grows.

It changes no size. Task 93 does.

## Deliverables

1. **Three builds of `heltec_v3`:** `v0.6.0`, `v0.7.12` and this commit, each built in a
   directory of its own outside the tree. For each: the static RAM (`.data`, `.bss`,
   `.noinit`) in all, by archive and by symbol, the forty largest. If a tag no longer
   builds with today's toolchain, the report says why and uses the nearest that does.
   The totals are set against the three the reports already have (172 348, 205 884,
   222 740), and a difference is explained.
2. **The two differences,** `v0.6.0` to `v0.7.12` and `v0.7.12` to now, each as a table
   that adds up: MeshCore, RadioLib, `src/`, `lib/agent-core`, mbedtls, WiFi and lwIP,
   Bluetooth, the rest. **The second table is the answer to Thomas's question,** as a
   number, and the report says it in one sentence at its top.
3. **What is taken from the heap at start and kept,** which no map shows: the tasks'
   stacks (the loop's 16 384, the slots' 6 144 each, WiFi's, lwIP's, the timer's, the MQTT
   client's), WiFi's static buffers by count and size, the kept TLS connection, what
   MeshCore allocates when it begins, and every allocation of `setup()`. A table: bytes,
   file and line, and *read* or *measured*.
4. **`heltec_v4` at this commit,** the totals only, so a change's reach is known.
5. **The board says what it had.** Free heap and the largest block at fixed marks of the
   start: the settings open, the mesh begun, WiFi started, the first handshake of the
   uplink done, each slot's first connect done. One `boot` line under `status`' `heap`
   line, behind a seam and host-tested as `LoopStack.h`'s is. A paste from a board is
   then the half a session cannot measure.
6. **The RAM rail.** A tool beside `tools/check-frames.py` that reads each board's build
   and holds its static RAM against a figure in a file of this repository, per board. A
   build more than 1 024 bytes over fails with the symbols that grew, largest first, and
   the figure is only ever changed in the commit that needs it. It starts at today's
   figures. In CI, with a self-test.
7. **`docs/observer.md`'s table** says which release each figure was measured on, and
   has 16 December's reading beside it. The gate is not touched (task 94).
8. **The report ends with a list for task 93:** what could be given back on a V3, the
   bytes each from the map, and what each would cost. Among them, measured rather than
   guessed: MeshCore's tables at `MAX_CONTACTS=350` and `MAX_GROUP_CHANNELS=40` and what
   the agent uses of them; WiFi's buffers; Bluetooth in the build; `AgentClient.cpp`'s
   static bodies; `ResultBuffer`; task 78's four buffers (16 856 bytes by its own report);
   anything in the forty that is larger than its use.

## Acceptance criteria

- [ ] The report's first sentence says how many bytes of static RAM MeshCore 1.19 added on a V3, and deliverable 2's second table adds up to the difference of the two totals.
- [ ] The three builds' totals, and the forty largest symbols of each, are in the report.
- [ ] Deliverable 3's table is there, each row *read* or *measured*.
- [ ] `status` prints the `boot` line, and a test holds its words through the seam.
- [ ] The rail fails on a planted 2 000-byte array and names it (the self-test), and passes on this commit.
- [ ] No size is changed: the diff touches no flag of `platformio.ini` and no key of an sdkconfig, and the three images' sizes before and after are in the report.
- [ ] The report's *Not verified here* has: every figure that needs a board.
- [ ] `pio test -e native` green, every board builds, the frame rail and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Giving anything back (task 93) and the gate (task 94).
- The V4's and the M7's PSRAM.
- Flash size.
