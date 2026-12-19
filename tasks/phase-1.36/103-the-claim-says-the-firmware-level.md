# 103 — The claim says the firmware level

**Depends on:** 102
**Spec:** `lib/agent-core/include/agent/JobEnvelopes.h` (a claim's members ~L100–141), `lib/agent-core/src/JobEnvelopes.cpp` (where they are read, ~L368–375); `lib/agent-core/src/JobRunner.cpp` (`nextCliPrefix` ~L1040–1070, `awaitCliReply` ~L1073), `JobRunner.h` (`firmwareLevel` ~L542); `CliReplies.h` (`kCliPrefixVerLevel` ~L63, `cliLineTakesPrefix` ~L85); `tests/fixtures/contracts-ahead/` and its README
**Size:** one session.
**Model:** claude-opus-5

## Goal

A console line carries a two-character prefix where the repeater's firmware reflects
one, so that only a reply carrying this line's own prefix is its answer (task p1.10-49).
Whether it does comes with a login's answer. A job with no login has no such answer and
says so in its log: *this job has not been told the repeater's firmware level, so its
console lines carry no prefix*. A late reply to an earlier line can then be taken for
the answer to a later one.

Since task 102 a line may go out three times. On a path where an answer takes eleven
seconds (job 87186: 11 315 ms) the reply to the first try can arrive while the second is
awaited, and it is the answer the job wants.

After this task the claim says the level, and a reply to any try of a line is that
line's answer.

## The contract

The same words as meshmaster.dk's task 301.

**A claimed job may say `firmwareLevel`,** beside its `credential`, a number or absent:

```json
{"login":"none","credential":{"acl":3},"firmwareLevel":2}
```

It is the level the repeater's last answered login carried (MeshCore's
`FIRMWARE_VER_LEVEL`). A job that makes no login takes it for what a login would have
told it, so its console lines carry the prefix that level takes. A job that logs in
takes its own login's answer. Absent, a job that makes no login sends its lines with no
prefix, as before.

**The fixture** is `ClaimedJobFirmwareLevel.json`: the bytes of
`ClaimedJobLoginNone.json` with `,"firmwareLevel":2` before the closing brace.

## Deliverables

1. **`firmwareLevel` in a claim** is read and kept with the job.
2. **A job that makes no login** takes it where a login's answer would have given the
   level, so `nextCliPrefix` gives its lines the prefix that level takes. The log's
   sentence about no prefix is said only where the claim has none.
3. **A job that logs in** takes its own login's answer, whatever the claim says.
4. **A reply to an earlier try of the same line is that line's answer.** The report says
   how tries and prefixes meet today, and what it changed.
5. **The fixture** `ClaimedJobFirmwareLevel.json` in `tests/fixtures/contracts-ahead/`:
   copied from meshmaster.dk's `master` if its task 301 has landed there, else the
   contract's bytes. The README's count.
6. **RAM:** not more on a V3, but for the level's one byte a job.

## Acceptance criteria

- [ ] A `none` `cli` whose claim says `firmwareLevel` 2 sends its line with a prefix. With none in the claim, without one, and the log says so (the tests' names).
- [ ] A job that logs in and is answered at a level under `kCliPrefixVerLevel` sends no prefix though the claim says 2 (the test's name).
- [ ] A reply carrying the first try's prefix that arrives while the second try is awaited is the line's answer (the test's name).
- [ ] The fixture is read, and is the contract's bytes (the test's name).
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- meshmaster.dk saying it (its task 301).
- The level of a repeater nobody has logged in to.
