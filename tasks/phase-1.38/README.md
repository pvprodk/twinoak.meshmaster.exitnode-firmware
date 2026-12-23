# Phase 1.38 — a job that logs in tries as often

Written on 23 December. meshmaster.dk's half is its pile 4.72 (task 312). Neither waits
for the other.

**What was asked.** Thomas, 20 December: *"I tried getting Brædstrup and Give to send
adverts....but without luck"*. What was found that day was offered as two tasks, and on
23 December: *"yes, write both up"*.

**What was found.**

- **A job that logs in gets two tries of its login and one of its line**, where a job
  with no login gets three of its packet.
- **The way back goes out before every try of a login.**
- **A session does not keep the firmware level** its login was told, so a later job on it
  sends its console lines with no prefix.

**What this pile builds.** 105: three tries in every job, the way back once a job, the
level kept with the session.

**Chosen by me, his to change before the run:**

- **Three**, the number a job with no login has, and not a number of its own.
- **What may be repeated is not widened**: a line that changes something is sent once.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 105 | [a-job-that-logs-in-tries-as-often](105-a-job-that-logs-in-tries-as-often.md) | — | three tries of a login and of a repeatable line in every job, one way back a job, the firmware level kept with a session |

```powershell
.\tasks\run-all.ps1 -Phase '1.38'
```

## Before the run (Thomas)

- Nothing. No pull request of a release is open (read on 23 December); #134, a
  contributor's on the observer, is open and is not in this pile's way.

## Models

`claude-fable-5-2` for 105: what a job sends again, on boards in the field. (Thomas, 23
December: *"feel free to adjust any tasks up from Opus if needed"*.)

## Afterwards (Thomas)

- A release (0.7.20), its own pull request merged at once, and each board's update
  started by a person.

## Follow-ups

`FOLLOWUPS.md`.
