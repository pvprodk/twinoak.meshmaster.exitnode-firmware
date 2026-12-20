# Phase 1.36 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas, after the release] One advert asked of a repeater two hops away,**
  through a board on this firmware: its page shows the one line, sent up to three times,
  and nothing else.
- [ ] **[Thomas, with Risskov] `status` after a day on this firmware:** free heap and the
  largest block, against 56 668 and 45 044 on 0.7.17.
- [ ] **[later] The restore's code** (`restoreAcl`), once no server asks for one.
- [ ] **[later] `config.read` is thirty lines in one job.** With the follow-up of the
  same name in meshmaster.dk's pile 4.66.
- [ ] **[later] The fixtures that wait** are some two dozen: the sync
  (`tools/sync-fixtures.ps1`).
- [ ] **[next] `ClaimedJobFirmwareLevel.json` against that repository's `master`,** once its task
  p4.66-301 has landed there: it was written from the contract's line on 19 December because pile
  4.66 had run its task 298 and no more, so the byte-for-byte comparison, the sync and the
  deletion are all still owed (`tests/fixtures/contracts-ahead/README.md`).

## Review of 102 and 103 (19 December, from the reports; `runClockSync` was read)

Both merged (#129, #130 and #131), each in two sessions: 102's first stopped because the
release's own pull request for v0.7.17 (#128) was still open, which the pile's README should
have named under *Before the run* and did not; 103's first was cut off when the computer
was switched off, its work pushed.

- [x] **102 is what was asked,** by its report: 1 401 native tests, three boards, every
  rail. A V3's static RAM 206 484 to 206 492, the eight bytes one count a row in the store
  of ways back; flash 672 bytes less. Recorded.
- [x] **One test of task 96 was edited** (102): the closing line after a silence went for
  every job, one that logs in too. That is the contract's sentence and what was wanted.
  Recorded.
- [x] **`board` may be repeated** (102) though the contract's table does not name it. Right
  by the table's own rule, and it is one of a `config.read`'s lines. Recorded.
- [x] **The removal of a board's own key goes three times with no login** (102) and says
  `confirmed: false` when none is answered. An apply's own closing line and what it
  withholds are untouched. Recorded.
- [ ] **[later] `time` sent twice cannot say what it did** (102). When the first send set
  the clock and its answer was lost, the second is answered *(ERR: clock cannot go
  backwards)* and the job ends failed with the clock set. A repeater whose clock is
  ahead answers the same at the first try (TwinOak Brædstrup's is 28 hours ahead). The
  next reading of the clock tells the two apart, the result does not.
- [x] **103: one prefix a line, carried by every try,** so the reply to the first try that
  arrives during the second is the line's answer; two calls of the same text still draw
  two. `sizeof(ClaimedJob)` is 6 704 before and after; a V3 is at 206 496, four bytes of
  the linker's fill; flash 372 more. Recorded.
- [x] **The claim's level is read only where the job makes no login** (103); a value
  outside a byte is read as absent, and 0 is *told, and told 0*. Recorded.
- [ ] **[Thomas] The branch `task/p1.36-103-the-claim-says-the-firmware-level` on origin**
  could not be deleted by the driver.
- [ ] **[Thomas, with a board] Walk items 28 and 29 of `docs/console.md`:** a silence
  counted (three requests and no login), three silent jobs and the way back before the
  fourth, a repeater really in a region load, and two sends of one line carrying the same
  two characters.

## Found after meshmaster.dk's pile 4.66 landed (20 December)

- [x] **`ClaimedJobFirmwareLevel.json` is the same bytes in both repositories** (sha256
  `cfaa59d9…`, this repository's `contracts-ahead/` against that one's `master` at
  `13d766a`). The sync and the deletion are still the item above.
- [ ] **[next] The result of an answered login does not say its level** (103). That
  server reads `firmwareLevel` from a result and hands it back in the claim, and this
  firmware writes it into none (`JobEnvelopes.cpp` writes `loggedInAs` ~L626 and no level
  beside it). So no claim ever carries one, and a job with no login sends its console
  lines with no prefix. With three tries a line (102) two tries of one line can both be
  answered, and the second answer is taken for the next line's. My contract for 103 said
  where the level goes and not where it comes from. For a task: an answered login's
  result carries the level its answer did.
