# 105 — A job that logs in tries as often

**Depends on:** — (piles 1.36 and 1.37 are on `master`; v0.7.19 is released).
**Spec:** `tasks/phase-1.37/FOLLOWUPS.md` (*Found in production, 20 December*); `lib/agent-core/include/agent/CliReplies.h` (`kNoLoginMaxTries` ~L174) and `JobRunner.h` (the rule's own words, ~L811–822); `lib/agent-core/src/JobRunner.cpp` (`tellTheWayBack` ~L263 and `tellTheWayBackIfOwed` ~L331; the login and what it tells, ~L600–625; `exchange` ~L925 with its attempts ~L932; `request` ~L994; `openTheConsole` ~L1179; `cliLine` ~L1188; the prefix and the level, ~L1051–1075 and ~L1234; the sessions' table, ~L3339); `docs/library.md` (the rails: one send per command); `docs/console.md`; meshmaster.dk's `tasks/phase-4.72/312-a-command-is-judged-by-what-was-seen.md`, read only.
**Size:** one session.
**Model:** claude-fable-5-2

## Goal

Pile 1.36 gave a job that makes no login three tries of its own packet and left a job
that logs in *as it was*. That was the reviewer's choice, and on 20 December, with every
exit node on 0.7.19, it showed. While a pair has not risen to admin every command is a
job that logs in, and on a path that answers one exchange in three:

- jobs 89130 to 89132 and 89135, 89136 were each the way back and a login, twice, and
  where the login was answered, the line `advert` once;
- job 89129's second and third attempts ran on the session job 89132 had opened, 43 and
  471 seconds old, and said *this job has not been told the repeater's firmware level, so
  its console lines carry no prefix*.

So a login had two tries where a bare request has three, a line that may be repeated had
one, the way back was sent again before every try, and a session forgot the level its own
login was told.

## Deliverables

1. **Three tries in every job**, of a login and of a line or request that may be
   repeated: one number, the one a job with no login has. What may be repeated is what
   pile 1.36 decided, not widened here: a `set` is still sent once.
2. **The way back once a job.** It is told before the first send that needs it and not
   again before each try of the same exchange. Say what a job that floods does.
3. **A session keeps the level.** The firmware level a login's answer told is kept with
   the session and is the job's level when a later job runs on it. One byte a session:
   the report gives the static RAM before and after on each board.
4. **The log says the try**: which try of how many, as a job with no login says it.
5. **The documents and the rails in step**: `docs/library.md`, `docs/console.md`
   (`sessions`), and the rail *one send per command* read against the new count, not
   loosened.

## Acceptance criteria

- [ ] A login unanswered twice and answered at the third try is one job that logged in (the test's name); unanswered three times it ends as it ends today, after three (the test's name).
- [ ] A repeatable line after an answered login is tried up to three times; a `set` once (the tests' names).
- [ ] One way back in a job of three login tries (the test's name, the fake's count).
- [ ] A job on a session another job opened carries the prefix that session's level calls for (the test's name).
- [ ] Static RAM on every board, before and after, in the report; the RAM rail green.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

The server's half (a pair that rises at its answered login). A login by key. What may be
repeated. A release.
