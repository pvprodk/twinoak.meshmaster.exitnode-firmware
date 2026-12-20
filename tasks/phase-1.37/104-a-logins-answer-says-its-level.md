# 104 — A login's answer says its level

**Depends on:** —
**Spec:** `lib/agent-core/src/JobEnvelopes.cpp` (a result's members in the order the server's record has them: `loggedInAs` and the two clocks ~L618–636, and what follows them; a claim's `firmwareLevel` ~L403); `lib/agent-core/include/agent/JobEnvelopes.h` (`JobReport` ~L423, the result's size ~L549); `JobRunner.h` (the level a login told this job, ~L534–547); `lib/agent-core/src/JobRunner.cpp` (where a report is filled, ~L3180–3210); meshmaster.dk's `src/MeshMaster.Contracts/Envelopes.cs` (`JobResultReport.FirmwareLevel`), read and not changed; `tests/fixtures/contracts-ahead/` and its README; `docs/library.md`
**Size:** one short session.
**Model:** claude-opus-5

## Goal

Task 103 gave a job with no login the prefix of its console lines, from a `firmwareLevel`
in its claim. meshmaster.dk puts it there from what the pair's last answered login told
it, and reads that from a result's `firmwareLevel`. This firmware reads the level out of
every login's answer, uses it, says it in the job's log (*logged in as admin, firmware
level 2*) and writes it into no result.

So no claim has carried one. meshmaster.dk's task 303 now keeps a login by key on every
console job of a pair whose level it does not know, and for a board that never says it
that is every console job.

After this task an answered login's result says the level, once is enough for a pair,
and its console jobs go with no login and with their prefix.

## The contract

The same words as meshmaster.dk's task 303.

**A job's result may say `firmwareLevel`,** a number or absent:

```json
{"firmwareLevel":2}
```

It is the level this job's own answered login carried: MeshCore's `FIRMWARE_VER_LEVEL`,
one byte of the login's answer. Absent from a job that made no login, from a login
nobody answered, and from an answer that carried no level.

**The fixture** is `JobResultReportFirmwareLevel.json`: the bytes of `JobResultReport.json`
with `,"firmwareLevel":2` before the closing brace.

**A claim for a job that sends a console line says `login: none` only where it says
`firmwareLevel` too.** Where the pair's level is not known the claim has no `login`
member, class `admin`, `acl` 3 and no password, and the agent makes a login by key (the
contract of tasks p4.64-296 and p1.33-97): answered at admin, the job runs with the
prefix that answer's level takes, and no restore follows. Its result says the level, and
the pair's next such claim says `none`.

**A job that sends only requests** is claimed as before, whatever is known of the level.

## Deliverables

1. **The result of a job whose own login was answered says `firmwareLevel`:** the level
   that answer carried, at the place the server's record has it. With the admin
   password, by key or as a guest alike.
2. **Absent** from a job that made no login, from one that used a session an earlier job
   opened, from a login nobody answered, and from an answer that carried no level.
3. **The fixture** `JobResultReportFirmwareLevel.json` in `tests/fixtures/contracts-ahead/`:
   copied from meshmaster.dk's `master` if its task 303 has landed there, else the
   contract's bytes. The README's count.
4. **The result still fits** where `writeJobResult` builds it (`JobEnvelopes.h` ~L549),
   and the report says by how many bytes the longest envelope grew.
5. **RAM:** not more on a V3. The report gives the figures before and after.
6. `docs/library.md` where it lists a result's members.

## Acceptance criteria

- [ ] A job that logs in with the password and is answered at level 2 has `"firmwareLevel":2` in its result, where the fixture has it (the test's name).
- [ ] A login by key on a claim with no `login` member, class `admin`, `acl` 3 and no password says it too (the test's name).
- [ ] A `none` job, a job on a reused session, an unanswered login and an answer with no level have no such member (the tests' names).
- [ ] The fixture is read, and is the contract's bytes (the test's name).
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- meshmaster.dk reading it and deciding by it (its tasks 301 and 303).
- The level of a repeater nobody has logged in to.
