# 94 — One handshake at a time, and a gate that counts it

**Depends on:** 92
**Spec:** `src/observer/Connection.h` (the states ~L20–40; the gate ~L176–222; `kHeapYieldMs`) and `Connection.cpp` (`heapAllows` ~L279, `yieldHighest` ~L302, `onUplinkCall` ~L326, `tryToOpen` ~L429–460: *one handshake at a time* holds between the two slots only); `src/observer/Board.h` (`BoardProfile`); `src/net/MqttClient.cpp` (the reasons of an error ~L134–185; each slot runs on a task of its own) and `MqttClient.h` (`kTaskStackBytes`); `src/agent/KeepAlive.h` and `AgentClient.cpp` (when the uplink makes a handshake); `lib/agent-core/src/AgentLoop.cpp` (the heartbeat's six counters ~L397–406) and `Envelopes.h` (`ErrorCounter`); `docs/observer.md` (*The gate keeps watching* ~L394, the lines of `get mqtt.status` ~L449–483); `test/test_observer`, `test/test_connection`; meshmaster.dk's `AgentProtocol.cs` (~L470–483: what it keeps of a heartbeat's counters; read-only).
**Size:** one long session.
**Model:** claude-opus-5

## Goal

On 16 December Risskov, a Heltec V3, lost one observer slot to the heap guard and an hour
later both to transport errors, with `httpFailures` rising beside them. Its start had
taken the heap to 10 828 bytes with nothing else running.

The gate was built on 2 November's figures. It asks, before a slot opens, for what a slot
costs **at rest**, and a slot's own handshake takes far more than that while it lasts.
And only the two slots take turns: the uplink makes its handshake on the loop's task
whenever it must, while a slot makes its own on another. On a board without PSRAM the
two together are what the heap cannot hold.

Thomas: *"We need to find a solution for this."* Task 93 gives memory back. This task
makes the board careful with what it has, whatever that is: one handshake at a time, a
gate that asks for what a handshake really takes, and a slot that waits and says why
rather than one that tries and fails.

## Deliverables

1. **One TLS handshake at a time on a board without PSRAM,** the uplink's included. A slot
   does not begin to connect while a call of the uplink is in flight. An uplink call that
   has to open a connection waits for a slot's handshake to end, for 15 seconds at most,
   and then goes. Behind seams, and held by a host test with two slots and an uplink.
2. **A slot's handshake is measured,** as the uplink's call already is: free heap before,
   the least during, and when. `get mqtt.status` prints it per slot beside the uplink's.
3. **The gate asks for the handshake.** Until one has been measured on this boot the gate
   is today's. After that a slot opens only while free heap, less what the last
   handshake took, stays at or above the floor. One that may not open is
   `waiting-for-heap` with the three figures in its reason, and looks again as now.
4. **A V3 with too little for two runs one, and says so.** No rule picks which broker:
   the lower slot is the one that opened first. `status` and the heartbeat's observer
   say *1 of 2, waiting for heap*, not an error.
5. **A connect that fails says what the heap was:** free and largest block at the failure,
   after the reason it has today.
6. **Two counters in the heartbeat,** beside the six: `observerGaveWay` (a slot closed for
   the heap, all slots, since boot) and `observerErrors` (a slot's connection failed or
   was lost). Through a seam of the library, which knows neither. `errors` on the console
   lists them. The report says what meshmaster.dk does with a counter it has not seen,
   from its code.
7. **A slot's task says when its stack runs low.** Each has 6 144 bytes, and slot 1's
   least free was 1 716 a minute after a start (Risskov, 16 December). One warn line,
   once, when a task's least falls under 1 024. The report says which call path is the
   deepest it can find by reading; whether 6 144 is enough is a board's to say.
8. **`docs/observer.md`:** the gate as it now is, the new lines of `get mqtt.status`, and
   what a person sees on a V3 that holds one slot. And where it and `docs/console.md` say
   *both boards* of the broker slots, three boards have that answer (phase 1.28's
   follow-ups).

## Acceptance criteria

- [ ] With two slots and an uplink driven at random for a thousand steps, no two handshakes overlap, and the uplink never waits more than 15 seconds (the test's name).
- [ ] A slot whose handshake would take the heap under the floor waits, with the figures in its reason, and opens when the heap allows (tests).
- [ ] Before a handshake has been measured the gate decides as on `master` (the existing tests, unedited).
- [ ] On a board with PSRAM nothing waits for anything it did not wait for before (test).
- [ ] The stack's warn line is written once and not again (test, behind the seam).
- [ ] The heartbeat carries the two counters, and a consumer of the library that gives none sends the heartbeat it sent before, byte for byte (`test/test_envelopes`).
- [ ] The report's *Not verified here* has: a V3 on the air for a day with `get mqtt.status` at its start and its end.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Giving memory back (task 93).
- The floor's own value, which no bench has tested.
- Free heap on the exit node's page in meshmaster.dk (a follow-up there).
