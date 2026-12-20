# Phase 1.37 — a login's answer says its level

Written on 20 December. meshmaster.dk's half is its pile 4.67 (task 303), which closes the
hole by itself and is released first. This task is what lets a console job go with no
login again.

**What was asked.** Thomas, 20 December, told of the gap below: *"lets just fix it asap
and make a new release"*.

**What was found.**

- **Task 103 reads the repeater's firmware level from a claim, and nothing puts one
  there.** meshmaster.dk keeps the level from a result's `firmwareLevel` and hands it back
  in the claim. This firmware writes `loggedInAs` and the two clocks into a result
  (`lib/agent-core/src/JobEnvelopes.cpp` ~L626–636) and no level. My contract for 103 said
  where the level goes and not where it comes from.
- **So a job with no login sends its console lines with no prefix.** With three tries a
  line (task 102), two tries of one line can both be answered, and the second answer is
  taken for the next line's.
- **meshmaster.dk's task 303** gives a console job a login by key until it knows the
  pair's level. A board on 0.7.16 to 0.7.18 never tells it, so those jobs keep that login.

**Chosen by me, his to change before the run:**

- **Every answered login says its level,** with the password, by key or as a guest. One
  member, where the answer carried one.
- **No more RAM on a V3:** the job already holds the level its login told it.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 104 | [a-logins-answer-says-its-level](104-a-logins-answer-says-its-level.md) | — | `firmwareLevel` in the result of a job whose login was answered |

```powershell
.\tasks\run-all.ps1 -Phase '1.37'
```

## Before the run (Thomas)

- **The release's own pull request for v0.7.18 is merged.** Until it is, CI refuses every
  other pull request (`docs/release.md` §6), which is what stopped task 102.

## Models

`claude-opus-5`.

## Afterwards (Thomas)

- A release, at your word, its own pull request merged at once, and each board's update
  started by a person.
- On the first board: two console jobs to one repeater. The first logs in by key, and
  the second has no login and a prefix on its line.

## Follow-ups

`FOLLOWUPS.md`.
