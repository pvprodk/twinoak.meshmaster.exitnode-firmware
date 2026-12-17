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
