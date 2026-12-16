# 93 — A V3 gets memory back

**Depends on:** 92
**Spec:** task 92's report (its tables and its closing list) and its RAM rail; `platformio.ini` (MeshCore's flags ~L280–281, ~L412–413, ~L539–540); MeshCore at the pin: where `MAX_CONTACTS` and `MAX_GROUP_CHANNELS` size a table, and what the companion keeps on the file system of them; `src/mesh/` (what the agent uses of a contact); `lib/agent-core/include/agent/Sessions.h`; `sdkconfig.defaults` (WiFi's buffers ~L1243–1257, `CONFIG_BT_ENABLED` ~L417) and `tools/check-sdkconfig.py` (the rail a key of the build passes); `src/agent/AgentClient.cpp` (the static bodies ~L28, ~L492–649); `lib/agent-core/include/agent/ResultBuffer.h`; `src/update/Fetch.h` and `test/test_fetch` (an update still fetches); `src/platform/LoopStack.h` (why the loop has 16 384); `docs/observer.md`.
**Size:** one long session.
**Model:** claude-opus-5

## Goal

A Heltec V3 on 0.7.13 has about 39 000 bytes free with both observer slots up, where the
gate's figures of 2 November expect about 81 000, and its start takes it to 10 828
(Risskov, 16 December). Thomas: *"We need to find a solution for this."*

Task 92 says where the memory went. This task gives back **at least 30 000 bytes on a
V3**, counted as task 92 counts: static RAM from the map, and what is taken at start and
kept. Nothing a board does on the air changes, and no feature goes.

## Deliverables

1. **From task 92's list, largest first,** each in a commit of its own with the static
   RAM before and after from the rail's tool. A candidate that gives less than the
   report expected, or cannot be taken, is said so with its reason.
2. **MeshCore's tables at an exit node's size.** `MAX_CONTACTS` and `MAX_GROUP_CHANNELS`
   are a chat client's. The new figures come from what the agent can use at once (the
   repeaters it can hold a session or a path for, by this firmware's own bounds) and are
   written with that sum beside them. A board that already holds more stored contacts
   than the new table starts, keeps its identity and says in one log line what it left
   out (a test).
3. **WiFi's buffers,** only as far as Espressif's own figures for a small-memory build go
   and the map or task 92's table shows the saving. An update's fetch of 1.4 MB still
   passes its tests, and the throughput on a board is in *Not verified here*.
4. **Bluetooth out of the build** if MeshCore at the pin builds without it for these
   boards. Otherwise its memory released at start. Through `tools/check-sdkconfig.py`,
   for every board.
5. **This firmware's own static buffers,** where the map shows one larger than its use
   or two that are never used at once: `AgentClient.cpp`'s bodies share one where a test
   holds that no two calls overlap, and the same question for `ResultBuffer`, for the
   four buffers of the settings report (`tasks/phase-1.25/reports/78.md` ~L112–122: a
   body of 7 168, two copies of an ask's keys at 2 248 each, the heartbeat's reply at
   6 144) and for the rest of task 92's forty.
6. **The loop's stack stays at 16 384.** `LoopStack.h` says why it has it.
7. **The V4 and the M7** take the same changes where they share the code, and lose
   nothing.
8. **The rail's figures** are lowered to what the builds now are, in the commits that
   earned it.
9. **Docs**: `docs/observer.md` (the table: what is expected at rest now, marked *by
   arithmetic* until a board has said), `README.md`, `CHANGELOG.md`.

## Acceptance criteria

- [ ] `heltec_v3` has at least 30 000 bytes less static RAM and kept start-up allocation than task 92 recorded for this pile's first commit, by task 92's method; or the report lists every candidate, what it gave and what stood in the way of the rest.
- [ ] Each change is one commit with its two figures (the list, in the report).
- [ ] The frame rail holds: no frame a board sends has changed.
- [ ] A stored contact file larger than the new table is survived (the test's name).
- [ ] `test/test_fetch` green and unedited.
- [ ] `tools/check-sdkconfig.py --built` green for the three boards.
- [ ] The report's *Not verified here* has: `status`' `heap` and `boot` lines on a V3 with both slots up, an update fetched over WiFi, and a day on the air.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- The gate and the order of handshakes (task 94).
- Removing a feature, a job type or a console command.
- The TLS buffers' sizes (`CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN`): a broker's record is what it is.
