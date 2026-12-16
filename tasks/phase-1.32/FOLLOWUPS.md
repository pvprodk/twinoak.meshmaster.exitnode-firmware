# Phase 1.32 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas, with Risskov] The paste after the release:** `status` and `get mqtt.status`
  a quarter of an hour after a start, both slots up.
- [ ] **[Thomas] Meanwhile, if Risskov keeps dropping:** one broker in place of two (the
  second slot's preset to `none` on its Settings tab), or its working interval from 10
  seconds back to 30.
- [ ] **[Thomas] A terminal left logging on Risskov** until it happens again: `status`,
  `get mqtt.status`, `errors` and `dump` before anything else is touched. Opening the
  port later may restart the board.
- [ ] **[94] A slot's task has 1 716 bytes of its 6 144 free at the least** (slot 1, a
  minute after a start, 16 December). Task 94 makes the board say when it runs low.
- [ ] **[this pile] Two older items are answered by 16 December's reading:** phase 1.25's
  *78 costs 16.9 kB of RAM* and phase 1.28's *the heap of a V3 with both broker slots
  up*. The reviewer ticks them there with this pile's review.
- [ ] **[next, not in this pile] `JobRunner::runClockSync` asks `clock_->hasTime()`** where
  it should ask whether the time is the network's (phase 1.27's follow-ups, from
  meshmaster.dk's task 275). Still so at f685212 (`JobRunner.cpp` ~L1995).
- [ ] **[later, meshmaster.dk] Free heap and its least since the start on the exit node's
  page:** a member of the heartbeat, and a pile there.
- [ ] **[later] Aarhus C and Grindsted** are the same board on the same firmware. Their
  `status` would say whether Risskov is alone.
