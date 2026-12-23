# Phase 1.37 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas, after the release] Two console jobs to one repeater** through a board on
  this firmware: the first logs in by key, the second has no login and its line carries
  a prefix.
- [ ] **[later] The fixtures that wait:** the sync (`tools/sync-fixtures.ps1`).

## Review of 104 (20 December, from the report; the code was not read)

Merged as #133, every box ticked. `VERSION` is 0.7.19.

- [x] **An answered login's result says `firmwareLevel`,** written last, after the result's
  data, from the level the job's own login told it and never from the claim's
  (`ctx.hasFirmwareLevel && !ctx.noLogin`). The envelope grew by 20 bytes at most, flash
  by 56 on the Heltecs and 64 on the M7, and a V3's static RAM is 206 492. Recorded.
- [x] **A repeater between the prefix and `FIRMWARE_VER_LEVEL` is read as level 0,** not
  as no level: a reply is zero-padded to the cipher's block, and the ninth byte is read
  out of the padding. Harmless, since 0 takes no prefix. Only the legacy `OK` reply says
  nothing. Recorded.
- [x] **A job through a unit's own door reports its level too.** Recorded.
- [x] **`JobResultReportFirmwareLevel.json` is the same bytes as meshmaster.dk's** (sha256
  `89cf9da7…`, against its `master` at `b8afa0a`). The sync is the item above.
- [ ] **[Thomas] The branch `task/p1.37-104-a-logins-answer-says-its-level` on origin**
  could not be deleted by the driver, like 103's before it.

## Found in production, 20 December, with every exit node on 0.7.19

Read on meshmaster.dk's job pages. The server's half is in its pile 4.67's follow-ups.

- [ ] **[next] A job that logs in gives its console line one try and its login two** (102
  left a job that logs in *as it was*, which was my choice). While a pair has not risen
  every command is such a job: jobs 89130 to 89132 and 89135, 89136 of 20 December were
  each the way back and a login twice, and where the login was answered, `advert` once.
  Three tries of a login and of a line that may be repeated, in every job.
- [ ] **[next] The way back goes out before every try of a login.** Once a job is what
  nothing waits for needs.
- [ ] **[next] A session an earlier job opened does not keep the level its login told.**
  Job 89129's second and third attempts ran on job 89132's session, 43 and 471 seconds
  old, and said *this job has not been told the repeater's firmware level, so its console
  lines carry no prefix*. One byte a session.
