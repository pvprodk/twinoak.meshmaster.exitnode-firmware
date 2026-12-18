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

## Review of 88, 89, 90 and 91 (17 December, from the reports; the code was not read)

All four merged (#112, #115 and #117 with the fix #118; 89 between them), every acceptance
box ticked. 88, 89 and 90 are in v0.7.15. **91 merged after that release was cut** and is
in the next one. None of it has met a board: each report's *Not verified here* is a bench
walk.

- [ ] **[next] The M7 does not build on Windows since pull request #114** (91's report).
  `platformio.ini` ~L545, `-include ${PROJECT_DIR}/src/mesh/CrcCheckedLR1110.h`: the
  backslashes of the path are eaten and the compiler finds no file. CI builds it on Linux,
  so the release is whole, but every session on Thomas's machine has to build the M7 in
  the container. I read that pull request before it was merged and did not see this.
- [ ] **[Thomas, with the M7's owner] WiFi coming back after the cable is pulled** (91).
  The driver is now taken down and brought up again, a sequence no test runs. If the M7
  ever fails to join WiFi after losing its cable, this is the first suspect. With it:
  what the PoE port draws before and after, which is the whole point of the task.
- [ ] **[Thomas, with a V3] The heap under an ask and under a follow** (88 and 89): the
  lowest free heap across `get`, `status`, `dump`, and across ten minutes of a follow at
  `log.level debug` with `log.frames on`. Under 16 384, the figure to lower is
  `kOutputCap`.
- [ ] **[Thomas, with two boards] A key moved** (90), and the one check no session can
  make: a key read off a node on MeshCore's own firmware set here, and the other way.
- [ ] **[next] The fixtures' sync** (88): `tools/sync-fixtures.ps1 -Commit master`, which
  also brings task 86's two flood payload fixtures across.
- [ ] **[Thomas] A 401 on a log post does not halt the board at once** (89): the next
  heartbeat does, 15 seconds later at most. Say if that is not good enough.
- [x] **A board sends at most 4 096 bytes of an answer** where the contract allows 8 192
  (88). A longer `dump` comes as its newest whole lines with `cut`. Recorded.
- [x] **A V3's log ring is 4 096 bytes of static RAM; a V4 and an M7 take 64 kB from
  PSRAM** (89). Recorded. So a V3 at `log.frames on` loses lines sooner.
- [x] **`get prv.key` prints `prv.key <HEX>`** where MeshCore prints `> <HEX>`; the 128
  characters are the same (90). It cannot be asked for from MeshMaster, which is right.
  Recorded.
- [x] **No line in `CHANGELOG.md` from 90 and 91**: nothing of `lib/agent-core` moved. As
  ruled for 95. Recorded.
- [x] **The follow is heard only from a heartbeat that said `log`** (89). Recorded.

## Found on a board, 18 December: task 91 and an M7 whose cable carries from boot

- [ ] **[next] 0.7.16 restarts such a board seconds after boot,** and exit node 11's
  update was undone by its trial (*restarted during the trial (Panic / exception
  reset)*, 22:38 on 18 December). Read from the code, not from the board, which nobody
  can reach with a cable: with the WiFi driver never started, the Arduino core's network
  event group is never made, and the uplink's `WiFiClientSecure` resolves the server's
  name through a callback that sets a bit on it. Task 91's report had the sentence *a
  board whose cable carries from boot makes none of them*, and my review of it asked for
  the wrong check (WiFi coming back after a cable is pulled). **Pile 1.35, task 100.**
