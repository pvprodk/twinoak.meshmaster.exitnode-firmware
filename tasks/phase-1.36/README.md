# Phase 1.36 — the fewest packets

Written on 19 December. meshmaster.dk's half is its pile 4.66 (tasks 298 to 302). Either
may run first: a server of today sends nothing these tasks cannot read, and an exit node
of today ignores what the new server adds. Task 103's fixture is copied from
meshmaster.dk's `master` when its task 301 has landed there, and written from the
contract when it has not.

**What was asked.** Thomas, 19 December, after an hour of adverts and console lines to
TwinOak Brædstrup that failed: *"Radiolinks are apparently very fragile and every extra
hop expotentionally decreases that chance of a package getting through. Ergo, we must
ALWAYS minimize the amount of packages. … always minimize the number of required packages
in a job to a bare minimum, even making compromises to archive it."* And: *"i'm pretty
sure that we do not need ANY logins again after an association is completed … we send way
to many messages and are too dependenant on all the messages arrive."* And: *"We should
implement this....i think this is a major reason to the frustration..."*

**What was found.**

- **The air loses, and evenly.** Brædstrup through two hops, 17 to 19 December: 584
  logins by key, 88 answered (15 %), and the same rate for a login with the password and
  for a request. The repeater's own `sentDirect` says it answered 31 to 45 % of what was
  sent and that 31 to 45 % of its answers got home. One hop less, Nr Snede: 30 %.
- **What this firmware adds to a job today.** A `status` with no login whose request
  goes unanswered is the request twice, the way back and a login by key (job 87174). A
  console line that goes unanswered is followed by the line that ends a region load,
  three times, and three silences are reported as a console that reads every line as a
  region name (jobs 87187 and 87188): 64 times in 100 on that path. Job 87186, minutes
  before them, had `OK` to `set name` from the same console. Job 87222 logged in, sent
  the closing line three times because its claim said so, and ended with its `advert`
  never sent.
- **A console line has one try in a job** (`runCli`, `runAdvertRequest`,
  `runClockSync`), a request two.
- **An advert asked for is seven packets today** when each is answered at once, and three
  of them have to arrive before the advert goes out. After both piles: two, and one.

**Chosen by me, his to change before the run:**

- **Three tries** of a request and of a line that may be repeated. The table is in task
  102's contract. `advert` is in it: a second advert is what a lost answer costs.
- **The way back again after three jobs in a row with nothing heard.** A repeater that
  restarts answers along the path it last wrote to flash, and nothing else would tell
  this board.
- **A claim's closing line, then the job's own lines whatever came of it.**
- **No more RAM on a V3.** Risskov on 0.7.17 has 56 668 free at rest and some 13 kB
  between it and a second slot that stays shut. This pile takes code out, and adds one
  count a repeater to the store of ways back.
- **A job that logs in** (a guest pair, an older server) runs as it does today.
- **Not in this pile:** `config.read` as thirty lines in one job, `password.set`, and the
  restore's code, which an older server's claim still reaches.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 102 | [a-job-is-its-own-packet](102-a-job-is-its-own-packet.md) | — | no login and no closing line after a silence, three tries, a claim's closing line and then the job's own, the way back after three silent jobs, the repeater's clock from a console reply |
| 103 | [the-claim-says-the-firmware-level](103-the-claim-says-the-firmware-level.md) | 102 | a console line's prefix with no login, and a reply to an earlier try taken |

```powershell
.\tasks\run-all.ps1 -Phase '1.36'
```

## Before the run (Thomas)

- Nothing. The notes in the `FOLLOWUPS.md` of piles 1.32 to 1.35 are uncommitted, and the
  driver's first commit takes them.

## Models

`claude-opus-5`.

## Afterwards (Thomas)

- A release, at your word, and each board's update started by a person.
- On the first board: one advert asked of a repeater two hops away. Its page shows the
  one line, sent up to three times, and nothing else.

## Follow-ups

`FOLLOWUPS.md`.
