# 95 — Every uplink call takes its turn

**Depends on:** —
**Spec:** `src/platform/Handshakes.h` (the whole comment; `awaitSlot` ~L86–89, `callBegan`/`callEnded` ~L80–83, `slotMayOpen` ~L97, `kHandshakeWaitMs`, the counters ~L111) and `Handshakes.cpp`; `src/agent/KeepAlive.cpp` (`CallInFlight` ~L26–39; the two places a call waits today, both where it opens a connection, ~L63–66 and ~L76–80) and `KeepAlive.h`; `src/observer/Connection.cpp` (`heapAllows`' second condition, `onUplinkCall`, `tryToOpen` ~L522) and `Connection.h` (`HandshakeCost`); `src/net/MqttClient.cpp` (where a slot takes and gives back the turn ~L216, ~L272, ~L282); `lib/agent-core/src/AgentLoop.cpp` and `JobRunner.cpp` (the calls made inside a job); `test/test_connection` (`Handshakes.*` ~L1143–1420: `NoTwoHandshakesOverlapAndTheUplinkNeverWaitsMoreThanFifteenSeconds`, `ACallOverAKeptConnectionWaitsForNothing`, `ASlotDoesNotBeginAHandshakeWhileACallIsInFlight`, `ABoardWithPsramTakesNoTurns`); `docs/observer.md` (the `turns` line); `tasks/phase-1.32/reports/94.md` and `tasks/phase-1.32/FOLLOWUPS.md` (the review of 94, and *Risskov's log of that reconnect*).
**Size:** one short session.
**Model:** claude-opus-5

## Goal

Task 94 made a board without PSRAM take one TLS handshake at a time: a slot against a
slot, and a slot against an uplink call that has to **open** a connection. A call over
the connection that is already open does not wait, and it takes 6 000 to 9 000 bytes
while it runs. Risskov, a Heltec V3 on 0.7.13, 16 December (UTC):

```
[22:24:44] I observer: slot 2 meshmapper: connecting to wss://mqtt.meshmapper.net:443/mqtt with token, root ISRG Root X1/X2
[22:24:46] I observations: 1 posted, 1 accepted
[22:24:48] I observer: slot 2 meshmapper: connected (root ISRG Root X1/X2; 2 connects)
```

and the next morning `heap free 37704, min ever 2740`. The post fell inside the
handshake, and the two together took the board to 2 740 bytes.

The gate's second condition (`free >= took + floor`) has no room for that call, and
`ACallOverAKeptConnectionWaitsForNothing` holds that it does not wait. With the memory
task 93 gave back the same moment should leave about 36 000, so nothing is on fire.

Thomas, 17 December, to *every uplink call waits for a slot's handshake on such a board,
15 seconds at most*: *"yes, do that"*.

## Deliverables

1. **Every call of the uplink waits its turn** on a board that takes turns: before it
   begins, for a slot's handshake to end, `kHandshakeWaitMs` at most, and then it goes.
   One rule in one place of `KeepAlive.cpp`. The two waits that are there today, where a
   call opens a connection, stay or are folded into it, whichever leaves one rule, and
   the report says which.
2. **A slot still does not begin under a call,** and nothing can wait for ever: a slot that
   asks while a call waits is answered as now, and a test holds the two together.
3. **A board with PSRAM waits for nothing,** as now (`ABoardWithPsramTakesNoTurns`,
   unedited).
4. **The tests say the new rule.** `ACallOverAKeptConnectionWaitsForNothing` becomes two:
   it waits on a board that takes turns, and does not on one that takes none. The
   thousand steps hold that **no call of any kind** overlaps a slot's handshake unless it
   waited the whole bound.
5. **The gate's sum is left as it is,** and its comment says why it needs no room for a
   call any more, and what the one exception is (a call that waited the bound and went).
6. **The calls made inside a job** wait like any other. The report lists them
   (`heartbeatIfOverdue`, an extend, a progress, the result), says how long each can
   wait, and whether a repeater's reply can arrive unread while the loop's task rests.
   If one can, the report says so plainly and stops there: what to do about it is a
   decision, not this task's.
7. **`get mqtt.status`'s `turns` line** and its paragraph of `docs/observer.md` say *calls*
   where they said a call that opens a connection. `CHANGELOG.md` and a release note.

## Acceptance criteria

- [ ] Two slots and an uplink driven at random for a thousand steps: no call overlaps a slot's handshake unless it waited 15 seconds, and none waits longer (the test's name).
- [ ] A call over a kept connection waits on a board that takes turns and not on one with PSRAM (the tests' names).
- [ ] A slot that asks while a call waits, and a call that asks while a slot is handshaking, both end (the test's name).
- [ ] The report has deliverable 6's list, with the longest wait of each call.
- [ ] The report's *Not verified here* has: a V3 with a slot made to reconnect while a job runs, and the `turns` line after it.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- The uplink's dip in the gate's sum: with nothing overlapping it is not needed.
- The 15 seconds, the floor, and what a slot costs.
- Skipping or reordering any call of a job.
