# Phase 1.32 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [x] **[Thomas, with Risskov] The paste after the release:** `status` and `get mqtt.status`
  a quarter of an hour after a start, both slots up.
- [ ] **[Thomas] Meanwhile, if Risskov keeps dropping:** one broker in place of two (the
  second slot's preset to `none` on its Settings tab), or its working interval from 10
  seconds back to 30.
- [ ] **[Thomas] A terminal left logging on Risskov** until it happens again: `status`,
  `get mqtt.status`, `errors` and `dump` before anything else is touched. Opening the
  port later may restart the board.
- [x] **[94] A slot's task has 1 716 bytes of its 6 144 free at the least** (slot 1, a
  minute after a start, 16 December). Task 94 makes the board say when it runs low.
  Done: one warn line under 1 024. The deepest path, by reading, is the certificate
  check of the handshake, about 3 kB.
- [x] **[this pile] Two older items are answered by 16 December's reading:** phase 1.25's
  *78 costs 16.9 kB of RAM* and phase 1.28's *the heap of a V3 with both broker slots
  up*. The reviewer ticks them there with this pile's review.
  Ticked on 17 December, there and in phase 1.27. Also ticked: phase 1.28's *both
  boards* (94 reworded the two files) and phase 1.21's *one result the server refuses*
  (task p1.22-72 took it).
- [ ] **[next, not in this pile] `JobRunner::runClockSync` asks `clock_->hasTime()`** where
  it should ask whether the time is the network's (phase 1.27's follow-ups, from
  meshmaster.dk's task 275). Still so at f685212 (`JobRunner.cpp` ~L1995).
- [ ] **[later, meshmaster.dk] Free heap and its least since the start on the exit node's
  page:** a member of the heartbeat, and a pile there.
- [ ] **[later] Aarhus C and Grindsted** are the same board on the same firmware. Their
  `status` would say whether Risskov is alone.

## Review of 92 (17 December, from the report; the code was not read)

Merged as #107 after 76 minutes. 1 158 cases green, three boards built.

- **Thomas's question has a number: MeshCore 1.19 cost a V3 160 bytes of static RAM.**
  `v0.7.12` 223 156, `master` 223 308.
- **Where it went:** `v0.6.0` 189 452 to `v0.7.12` 223 156 is +33 704, and all of it is
  this firmware's own globals under `src/`. 16 832 is task 78's settings table, 14 429
  is pile 1.15's update. The rest of what Risskov's console showed is its two broker
  slots, which 2 November's 120 392 was measured without. Nothing leaks.
- **Three things this pile's README had wrong, and they were mine.** MeshCore's tables at
  `MAX_CONTACTS=350` are not in the image at all (`BaseChatMesh` is not linked: 0 bytes).
  Bluetooth is 4 bytes. And the shortage is 33 856 of static RAM, not the 42 000 I read
  off the gate's figures.
- **Left behind:** `tools/check-ram.py` and `tools/ram-figures.json` (a step of every
  board's CI job), the `boot` line of `status` with six marks, `docs/observer.md` with
  the release each figure was measured on.
- [x] **[Thomas, with Risskov] The `boot` line.** No session can print it. `settings` near
  104 000 says the arithmetic holds; the steps after it say what WiFi, the kept
  connection and each slot take today.
- [ ] **[later] The WiFi task's stack** is the one row of the report's table with no
  number. The `mesh` to `wifi` step of the `boot` line has it inside.
- [ ] **[later] `release.yml` does not run the RAM rail.** The report's reason holds (a
  release is cut from a `master` whose CI was green), and it is a choice to know of.
- [ ] **[none] The report's example of the `boot` line is not a reading.** Its figures are
  2 November's and a slot's stack figure stands on the loop's line.
- [ ] **[none] 92 says 43 suites and 94 says 41.** The tree has 41 `test_` directories, and
  the case counts run on: 1 158, 1 168, 1 184.

## Review of 93 (17 December, from the report; the code was not read)

Merged as #108 after 123 minutes, nine commits. 1 168 cases green.

- **33 024 bytes back on every board:** 26 624 of static RAM (a V3 is at 196 756) and
  6 400 of heap, which is four of WiFi's eight static TX buffers at Espressif's own 1.6 kB
  each, read and not measured. The task asked for 30 000.
- **Five taken:** the four reply bodies of `AgentClient.cpp` share one (10 240), a
  result's data lives in the tail of its body (8 192), the settings report is written in
  the call's buffer (6 144), the offline arena is the largest result and no more
  (2 048), and the TX buffers.
- **Ten not taken, each with its reason, and four of them correct task 92's list:** the
  neighbours' buffer is its own bound (20 entries of 512), FTM is held in by Espressif's
  precompiled library, the config snapshot is the contract's bounds, the batch's JSON
  would cost a second POST.
- [ ] **[later] `MAX_CONTACTS` 8 and `MAX_GROUP_CHANNELS` 1 are in `platformio.ini` and do
  nothing today.** They take effect the day a sync of MeshCore links `BaseChatMesh`. The
  review of that sync should look for it.
- [ ] **[Thomas, with a board] Four walks only a board can make:** *Apply* on the Settings
  tab and the revision moves (the report shares the call's buffer); a long `config.read`
  posted and taken (its data is in the body's tail); an update fetched over WiFi and how
  fast (four TX buffers; `CONFIG_ESP32_WIFI_STATIC_TX_BUFFER_NUM` is the line to put back);
  a result kept while the server is away (the arena holds one large result, not two).
- [x] **[Thomas, with Risskov] About 73 000 free** a quarter of an hour after a start with
  both slots up is what the arithmetic says, against 39 896.

## Review of 94 (17 December, from the report; `heapAllows` and the turn's two flags were read)

Merged as #109 after 96 minutes. 1 184 cases green, the RAM rail 192 bytes over 93's
figures and inside its allowance.

- **One handshake at a time** on a board without PSRAM (`src/platform/Handshakes.*`): a
  slot takes the turn, and an uplink call that has to open a connection waits for it,
  15 seconds at most, and then goes. A V4 and an M7 take no turns.
- **A slot's handshake is measured** and the gate has a second condition once one has
  been: free heap at or above what the last handshake took plus the floor. A slot that
  may not open waits with the three figures in its reason, and the board says *1 of 2,
  waiting for heap*.
- **A failed connect says the heap** after its reason. **Two counters** go with the
  heartbeat, `observerGaveWay` and `observerErrors`; the session read in meshmaster.dk's
  code that a counter it has not seen is stored and listed as it comes, so nothing has to
  be deployed there. **A slot's task warns once** under 1 024 bytes of stack.
- [x] **[next] The second condition has no room for a call over the kept connection.** Read
  in `Connection.cpp`: `free < h.took() + kHeapFloorBytes`. Only a call that opens a
  connection waits for a slot's handshake. One over the kept connection does not, and it
  dips about 6 200. If it lands inside a handshake the gate let through with nothing to
  spare, its lowest is under the floor and `onUplinkCall` closes the slot that is
  opening for ten minutes, which is 16 December's first failure again. With 93's bytes
  there should be room in practice. The uplink's measured dip belongs in that sum.
  **Seen, not supposed** (Risskov's log, 16 December, UTC): slot 2 connecting from
  22:24:44 to 22:24:48 and `observations: 1 posted` at 22:24:46, on the reconnect that
  took the heap to 2 740. So this is the next thing to take, with or before pile 1.31.
  Written on 17 December as task 95 of pile 1.31 (*every uplink call takes its turn*),
  at Thomas's word. Ran the same day and merged as #110: ticked. Its review is in that
  pile's follow-ups, with the one thing it found.
- [ ] **[none] The turn's two flags are `volatile` with plain assignment,** taken on the
  loop's task and released on esp-mqtt's. The header says it is the bargain
  `TlsHeap.cpp` strikes.
- [ ] **[Thomas, with Risskov, after a day] `get mqtt.status`:** the `handshake slot N`
  lines (what a slot's handshake takes on this board, which nobody knows yet), the
  `turns` line (`went anyway` above 0 is to be sent back), and whether it holds two
  slots or one.
- [ ] **[Thomas] The two counters on Risskov's page** after its first heartbeat on the
  release.
- [ ] **[open] 16 December's second failure is not explained by this pile.** Both slots
  backing off with a transport error and `httpFailures` rising. A heap that now stays
  away from the floor rules memory in or out, so the terminal left logging still counts.
  17 December, Risskov still on 0.7.13 and up 12 h 45 min: `min ever 2740`. In that
  time slot 2 lost its broker once and joined again at 22:24:48 UTC (`2 connects, 2
  error(s)`, ten more packets dropped), with slot 1 up and the uplink calling every
  10 seconds. So one reconnect took the heap to 2 740 bytes and got away with it. The
  evening before, the same moment with a little less luck is the likely whole of that
  failure: memory, though no line shows the two together.

## The reading before the release (17 December, Risskov on 0.7.13, up 12 h 45 min)

Thomas's paste, for setting 0.7.14's against. His position and network name are not copied.

- `heap free 37704, min ever 2740, largest block 24564`. The loop's stack: 9 200 free at
  the least.
- Uplink: 1 handshake for 1 742 calls, 0 memory failures. The last call from 37 712 to
  28 432, a dip of 9 280 where the start measured 6 228. The gate now asks 49 228.
- Slot 1: connected since the start, 0 errors. Slot 2: 2 connects, 2 errors, connected
  again since 22:24:48 UTC. Neither gave way. Stacks as at the start (1 716 and 3 020).
- 138 jobs, 431 transactions, `httpFailures` 0.
- **What a slot's handshake takes on this board, by this reading:** with one slot down
  the board has about 48 000 free, and it went to 2 740. So about 45 000, less whatever
  call of the uplink fell inside it. Task 94's `handshake slot N` line will say it
  outright.
  The log has that call: an observation post at 22:24:46, inside the handshake. So
  the handshake alone is nearer 36 000 to 39 000.
- **What that predicts for 0.7.14:** about 73 000 at rest with both slots, about 83 000
  with one down, about 38 000 at the least of a reconnect. The gate's second condition
  would ask about 61 000 and find 83 000, so two slots should hold.

## Risskov's log of that reconnect (16 December, UTC, sent by Thomas on 17 December)

- 22:24:23 the broker closed slot 2's connection (`the server closed the connection`,
  after ESP's own `TRANSPORT_WS: Error read data`). Next attempt in 5 s.
- 22:24:27 connecting; ESP says `TRANSPORT_WS: Sec-WebSocket-Accept not found`, and the
  slot's reason is `transport error (esp 0x0, tls -0x0000)`. So TLS was made and the
  upgrade to a WebSocket was not answered as one: a broker coming back up behind its
  front door looks like this. Next attempt in 10 s.
- 22:24:44 connecting, 22:24:46 an observation posted, 22:24:48 connected.
- **So that reason text is also what a refused upgrade prints.** On the evening of the
  16th both slots showed it at once with `httpFailures` rising, which two brokers do not
  do together, so memory is still the likelier reading of that one. The text alone does
  not say which. Task 94's heap figures after the reason will.
- **Two handshakes in twenty seconds and a call inside the second** is where 2 740 came
  from. Nothing of it is the board's fault, and it got through.
- Beside it in the same log: `TwinOak Base` answered a login with a clock 201 478 s ahead
  of this board's (2 days 8 hours).

## Read on Risskov, 19 December (0.7.17, a Heltec V3; pasted by Thomas)

Two pastes of `status` and `get mqtt.status`: two and a half minutes after a start, and 91
minutes after it. Three items above are ticked on them.

- [x] **At rest with both slots up: 56 668 free, the largest block 45 044,** the same at 91
  minutes as at two and a half. On 0.7.13 the board had 38 to 40 kB free and a largest
  block of 24 600. **Not the 73 000 the arithmetic said:** some 9 700 of the difference is
  static RAM added since (the console, the followed log, the table of ways back, the
  job's log), about 6 000 is not accounted for. Recorded.
- [x] **The `boot` line** (free / largest block): settings 160 784 / 139 252, mesh 154 064 /
  139 252, wifi 102 060 / 94 196, uplink 75 880 / 57 332, slot 1 56 668 / 45 044, slot 2
  55 216 / 45 044. `settings` is not *near 104 000*: that figure was the old layout's.
  Recorded.
- [x] **A slot's handshake takes 44 704 and 46 344,** not the 36 to 39 kB reckoned, so the
  gate asks for 62 728 free to open a slot. With one slot down the board has about 76 kB:
  some 13 kB to spare, which is what a V3 has left for anything new. Recorded.
- [x] **Turns and slots at 91 minutes:** 2 calls waited, the longest 2 145 ms, none went
  anyway, no slot held back; each slot connected once and gave way 0 times; the uplink one
  handshake for 169 calls, no memory failure, a call's dip 6 228. Recorded.
- [ ] **[open] The least ever free went from 23 988 to 22 368 between the two pastes** with
  no handshake in between (each slot and the uplink still at their first). Something
  takes the heap some 34 kB under its rest for a moment and no line of `status` says
  what. It is 6 kB over the floor of 16 384. To watch in the paste after a day.
- [ ] **[Thomas, with Risskov, after a day]** the same two commands once more: whether the
  largest block still stands at 45 044 (it is what a firmware download's TLS records have
  to fit in, and 0.7.13 lost it), and how far the least ever free has gone.
- [x] **Stacks:** the loop task's least free 9 040 of 16 384 (10 416 at two and a half
  minutes), slot 1's task 1 700 of 6 144 as on 0.7.13, slot 2's 3 028. Recorded.
