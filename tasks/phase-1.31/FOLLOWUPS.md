# Phase 1.31 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas, with a V3] The heap under an ask and under a follow,** if 88 and 89 could
  only do the arithmetic: the lowest free heap of an uplink call with both slots up, and
  whether a slot gave way.
- [ ] **[Thomas, with two boards] A key moved:** read off one, set on the other, the same
  identity after a restart.
- [ ] **[the M7's owner] WiFi off on the cable,** in `status`, and the PoE port's draw
  before and after if he can read it.
- [x] **[later] Bluetooth out of the build?** Task 91's report has what it costs.
  Answered before 91 ran, by pile 1.32's task 92: nothing starts it and it is 4 bytes of
  RAM. Nothing to take.
- [ ] **[later] The log's tail kept through a power cut.** Not in this pile: a follow only
  helps while the board is up, and the M7 that goes dark on PoE loses its ring with its
  power.
- [x] **[next] The sync of 11 December is not reviewed** (`tasks/sync`, MeshCore
  companion-v1.19.0, #95), nor what else went into 0.7.13.
  Reviewed on 17 December: `tasks/sync/FOLLOWUPS.md`. What else went into 0.7.13 was
  nothing: its tasks added no global (phase 1.32, task 92).

- [ ] **[next] The console's six fixtures wait** in `tests/fixtures/contracts-ahead/`:
  meshmaster.dk's pile 4.63 had not run when 88 was written, so they were written here from the
  task's own line. **The comparison itself is done** - that pile landed on 17 December (`df4ae5d`)
  while 88 waited for the release's pull request, five of the six are the copied bytes exactly, and
  the sixth, `HeartbeatReplyConsole.json`, was corrected here to the copied file (`pollIntervalS`
  15, not the 30 of the settings sibling it was shaped from; task 88's report, section 6). What is
  left is the sync: `tools/sync-fixtures.ps1 -Commit master`, point the tests at
  `tests/fixtures/contracts/` and delete the waiting ones. 88 did not run it because the set also
  brings task p1.29-86's `RouteFloodPayload.json` and a second flood sample across, and those two
  are that task's to repoint.

- [ ] **[next] The followed log's three fixtures wait** in the same place
  (`ConsoleLog.json`, `HeartbeatConsoleLog.json`, `ConsoleReplyFollow.json`): meshmaster.dk's
  task p4.63-293 was still on a branch when 89 ran, so they were written here from the task's
  own line. **They were compared off that branch** - the clone beside this repository - and all
  three are the same bytes as the files it generates; `HeartbeatConsoleLog.json` moved to get
  there, from the contract's three-line sample of commands to this board's twelve with `log`
  appended. A branch is not a contract, so the comparison against `master` is still owed, and
  then the sync with the console's six above - the same single run of
  `tools/sync-fixtures.ps1 -Commit master` brings all ten across.

## Review of 95 (17 December, from the report; the code was not read)

Merged as #110 after 63 minutes, run alone (`-From 95`). 1 186 cases green, three boards
built, no byte of static RAM added.

- **Every call of the uplink waits its turn** on a board without PSRAM: four lines in
  `KeepAlive.cpp`. The call is marked in flight first and then waits, so no slot begins
  under a call that is waiting. Task 94's two waits are folded into the one, so a call
  cannot wait twice. The gate's sum is untouched and its comment says why. A V4 and an M7
  wait for nothing.
- **A call over the kept connection can now take 30 seconds at the worst** where it took
  15, and one that opens a connection 70 as before. Both inside the watchdog's 90.
- [ ] **[Thomas to decide] A repeater's reply can go unread while a call waits.** The
  report's one finding. The wait rests the loop's task with `delay` and pumps nothing.
  MeshCore's radio is out of receive after one frame until that frame is read, so a second
  frame in that time is lost. And the job pump's overdue heartbeat can take the wait
  inside a job's own window for a reply, so a reply that did come can be counted *no
  answer*. It is bounded at 15 seconds, it needs a slot's handshake and a job's wait to
  meet, and no log shows it. Task 94 already had this window for a heartbeat that had to
  open a connection; 95 widens which heartbeats can open it. Three ways out: the mesh
  pumped inside the rest; the pump's heartbeat let through with room for it in the gate;
  or, the reviewer's pick, **the pump's heartbeat put off while a slot holds the turn**
  and sent when it is free, or after the 15 seconds.
- [ ] **[Thomas, with a V3] The report's walk:** a slot made to reconnect while a job runs,
  then the `turns` line (`went anyway` should be 0) and no new *no answer* in the job.
- [ ] **[Thomas] `origin/task/p1.31-95-every-uplink-call-takes-its-turn` could not be
  deleted** by the driver.
- [ ] **[none] No line in `CHANGELOG.md`,** where the task asked for one: that file is the
  library consumer's and nothing of `lib/agent-core` moved. The release note is there.
- [ ] **[none] The report says 0.7.15 once** where the release it will be in is 0.7.14.
