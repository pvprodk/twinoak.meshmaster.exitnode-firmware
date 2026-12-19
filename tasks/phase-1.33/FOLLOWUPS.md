# Phase 1.33 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas] Ebeltoft's load closed by hand** (one space from the app), and what it
  answered.
- [ ] **[Thomas, after the release] A bench repeater put into `region load` by hand** and
  closed by a job: task 96's *Not verified here*.
- [ ] **[Thomas, after both releases] An hour of reads counted on the air** for one pair
  at level 1, before and after.
- [ ] **[later] Telemetry pushed by the repeater** (MeshCore 1.19's subscribe) in place of
  an hourly request.
- [ ] **[later] `runClockSync` still asks `hasTime()`**, noted on 16 December.

- [ ] **[next] The region load's five fixtures wait** in `tests/fixtures/contracts-ahead/`
  (`ClaimedJobCloseRegionLoad.json`, the three results - one for each `state` - and
  `RegionLoadReport.json`): task 96 **copied** them from meshmaster.dk's `master` (`07f9d97`,
  its task p4.64-294), so the byte-for-byte comparison is already done and nothing is owed but
  the sync - `tools/sync-fixtures.ps1 -Commit master`, the tests pointed at
  `tests/fixtures/contracts/`, and the five here deleted. 96 did not run it for the reason task
  88 did not: the set also brings the console's nine and task p1.29-86's flood sample across, and
  those are pile 1.31's `FOLLOWUPS.md` to repoint. The two belong in one sync.

- [ ] **[next] The access list's four fixtures wait** in `tests/fixtures/contracts-ahead/`
  (`AgentHeartbeatAccessList.json`, `ClaimedJobLoginNone.json`, `JobResultReportLoginNone.json`
  and `JobResultReportLoginAfterSilence.json`): task 97 copied them from meshmaster.dk's **task
  branch** for its task p4.64-296 (`e501057`, 18 December) and not from its `master`, which did
  not carry the member yet. So unlike the region load's five above, the byte-for-byte comparison
  against `master` is **still owed** here, as it is for the log's three of pile 1.31 - and then
  the same sync, the tests pointed at `tests/fixtures/contracts/`, and the four here deleted.
  One sync brings all of them.

## Review of 96 and 97 (18 December, from the reports; the code was not read)

Both merged (#120, #121), every acceptance box ticked, no deviation of substance. Neither
has met a board. **The comparison the item above still owed is done:** on 18 December the
access list's four fixtures and the region load's four that meshmaster.dk also holds are
byte for byte that repository's `master` (`c76e5a8`). The sync is all that is left.

- [ ] **[next] A console line of a `none` job carries no reflected prefix** (97). The
  prefix is chosen from the repeater's firmware level, which comes off a login reply, and
  there is none. So for a pair at admin a late reply can be taken for the answer to a later
  line. The server has the repeater's firmware and could say it in the claim, or this board
  could keep the level from the day's login beside the way back. Tagged next in
  meshmaster.dk's pile 4.64 as well.
- [ ] **[Thomas] Eight rows of ways back** (97, 737 bytes): a ninth pair replaces the
  oldest, which costs one packet when that pair comes round again. The report takes eight
  to be more than one exit node carries. If an exit node of yours carries more than eight
  pairs, every read on it is two packets and not one, and the table wants widening.
- [ ] **[Thomas, with a bench] What a console that is gone costs:** three tries are a
  little over two minutes of a job by the report's arithmetic (96). One reading.
- [x] **Three lines are exempt from the check after a silence:** `reboot`, `region load`
  typed at the console, the board's own `setperm` (96). meshmaster.dk's task 294 has the
  same three. Recorded.
- [x] **No byte of the closing line's reply is logged** (96): it has no prefix, so a late
  `password now: …` could be taken for its answer. Recorded.
- [x] **`ApplyRun::Unreachable` is a new case** for a consumer of the library (96).
  Recorded.
- [x] **Timestamps with no login between sends** (97): the lead over the clock is 0 at
  every budget meshmaster.dk has sent, 1 second at a gap of 0; a restart inside it costs
  two packets, and the same was true before. No decision owed. Recorded.
- [x] **A blank login at admin is taken for `acl` 3 or above** (97). Recorded.

## Found in production, 19 December: three silences are read as a region load

Read on meshmaster.dk and in this repository's code; nothing was run on a board. The whole
reading is the project document `claude/acl-deep-dive.md`.

- [ ] **[next] The check after a silence (96, `readAsARegion`,
  `lib/agent-core/src/JobRunner.cpp` ~L1168) calls a lossy path a region load.** After a
  console line that goes unanswered in a job the repeater has answered once, the line that
  ends a region load goes out up to three times, and three silences are
  `regionLoad.state: unanswered`: nothing more is sent, the restore included, and
  meshmaster.dk marks the repeater. TwinOak Brædstrup through Kibæk answers about one
  exchange in seven (584 blank logins, 88 answered, 17 to 19 December), so three silences
  are 64 in 100 there, and 34 in 100 on Nr Snede's path. Jobs 87187 and 87188 of 19
  December did it minutes after job 87186 had `OK` to `set name` from the same console.
  The review of 96 did not ask what a path that loses packets makes of it.
- [ ] **[next] A marked repeater's job dies before its command** (`openTheConsole`
  ~L1157): the claim's `closeRegionLoad`, three closing lines unanswered, and the job ends
  unreachable with its own line never sent. On a path like Brædstrup's that is two jobs
  in three. A line read as a region name does no harm (no indent, so the loader skips
  it), so the command can go out after one closing line whatever came back.
- [ ] **[next] What the three tries cost:** each is a packet out and, when it arrives, one
  back, over every hop of the path, after every unanswered console line. For a pile:
  `unanswered` means *not known* and marks nothing; the check after a silence goes, or is
  one try; the server's half is in pile 4.64's follow-ups there.
