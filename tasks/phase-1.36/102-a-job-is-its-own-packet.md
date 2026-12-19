# 102 — A job is its own packet

**Depends on:** —
**Spec:** `lib/agent-core/src/JobRunner.cpp` (`tellTheWayBackIfOwed` ~L331, `noteRepeaterClock` ~L526, `ensureSession` ~L722, `loginAfterSilence` ~L898, `exchange` ~L936, `request` ~L1000, `closeRegionLoad` ~L1112, `openTheConsole` ~L1157, `readAsARegion` ~L1168, `cliLine` ~L1180, `restoreAcl` ~L1453, `runAclSet` ~L2092, `runConfigRead` ~L2249, `runCli` ~L2430, `runAdvertRequest` ~L2459, `runClockSync` ~L2485, the result's `login` ~L3188–3206); `lib/agent-core/include/agent/JobRunner.h` (`silenceEarnsALogin` ~L814), `CliReplies.h` (`cliSilenceIsTheAnswer` ~L110), `ConfigApply.h` (~L84–129), `Sessions.h` (`WayBackTold` ~L90, `WayBackStore` ~L102); `src/mesh/AgentMesh.cpp` (a console reply as it arrives, ~L825); `tasks/phase-1.33/96-a-region-load-is-closed.md` and `97-a-job-on-the-access-list.md` (the contracts this amends); `docs/field.md` and `docs/library.md` where those two wrote
**Size:** one long session.
**Model:** claude-opus-5

## Goal

TwinOak Brædstrup answers about one exchange in seven through its two hops, and every
packet a job cannot finish without divides its chance by seven.

Tasks 96 and 97 added three such packets to be surer. After a request with no login goes
unanswered, a login by key to learn why: job 87174 of 19 December was the request twice,
the way back and that login, none answered, and a login that is not answered says
nothing. After a console line goes unanswered, the line that ends a region load, three
times: jobs 87187 and 87188 sent them, heard nothing, and reported a console that reads
every line as a region name, minutes after job 87186 had `OK` to `set name` from it. And
for a claim that says a load may be open, three closing lines and then nothing: job
87222 logged in and ended with its `advert` never sent.

A console line has one try in a job today, so a lost answer is a failed job.

After this task a job is its own packet, and the same packet again on silence.

## The contract

The same words as meshmaster.dk's tasks 298 (*A region load*) and 301 (*A job on the
entry*). They amend the contracts of tasks 96 and 97.

### A region load

A repeater in region-load mode reads every console line as a region name and answers none.
One blank line ends it, answered `OK - loaded N regions`. Outside the mode the same line is
answered like any unknown command.

**The closing line** is one space with no prefix, each try a transaction with a timestamp
of its own, whatever the lease says.

**When it is sent, until it is answered and three times at most:**

| When | By |
|---|---|
| where a `config.apply` sends it: at the end of a `region load`, and when such an apply fails part-way | the apply |
| before a job's first console line, after its login where it has one | a job whose claim says `closeRegionLoad` |

**It is not sent because a console line went unanswered.** Silence is what a path that
loses packets sounds like, and a job does not spend three more packets to ask.

**A job whose claim says `closeRegionLoad` sends its own lines whatever the closing line
came to.** A line read as a region name does nothing, because it has no indent, and an
answer to any of them says the console is open.

**A claimed job may say `closeRegionLoad`** and **a job's result says `regionLoad`**, in
the bytes task 294 gave them:

```json
{"closeRegionLoad":true}
```

```json
{"regionLoad":{"state":"closed","tries":1,"regions":7}}
```

| `state` | It says | The server |
|---|---|---|
| `closed` | a load was open and this job closed it, `regions` loaded | takes the mark off and reads the regions again |
| `none` | the line was answered and no load was open | takes the mark off |
| `unanswered` | no try was answered: not known | makes no mark and takes none off |

**The mark** on a repeater is made by an apply of regions whose `region load` went out and
whose `OK - loaded` was not seen, or by a person. It is taken off by `closed`, by `none`,
by a console line of that repeater answered after the mark was made, by a `status` whose
uptime says the repeater restarted since, or by a person.

### A job on the entry

**A claim that says `login: none` is run with no login, no session and nothing but the
job's own packets.** The first request or line goes out at once.

**On silence the same packet goes out again,** each try with a timestamp of its own: a
request three times at most, a console line three times at most where it may be repeated
and once where it may not. No login is made to learn why, and no line is sent to find
out.

**A console line may be repeated** when running it twice leaves the repeater as running
it once does, or costs one more advert:

| May be repeated | Goes once |
|---|---|
| `get …`, `set …` except `set prv.key`, `ver`, `clock`, `neighbors`, `region` and the forms of it that only read, `advert`, `advert.zerohop`, `time …`, `setperm <this exit node's own key> 0` | every other line |

**A `none` job's result says `login: none`.** `afterSilence` is not sent any more, and a
server reads it from an older agent as it did.

**A `none` job does not end `unauthorized`.** Silence is `unreachable`.

**`clock.sync`, and an `acl.set` that takes off the exit node's own key,** are console
lines and may be claimed with `login: none` like the others. `password.set`, `discover`
and `route.flood` are not.

**The way back** on a `none` job is told when it is owed: before the first send to that
repeater along that path since the exit node started, before the first send after a
reply came flooded, and before the first send after three jobs in a row to that repeater
in which nothing was heard. Not otherwise.

**The repeater's clock.** A console reply carries the repeater's clock as a login's
answer does. A job that made no login fills the result's `repeaterClockS` and
`agentClockS` from its first console reply.

## Deliverables

1. **No login after a silence.** `loginAfterSilence` and what leads to it go for a job
   whose claim says `login: none`, and its result says `login: none`.
2. **Three tries** of a request, and of a console line the contract's table lets be
   repeated, in every job that sends one: `runCli`, `runAdvertRequest`, `runClockSync`,
   `runConfigRead`'s lines, the removal of this board's own key. One function in
   `CliReplies.h` is the table. A job that logs in keeps the tries and the session rule
   it has.
3. **No closing line after a silence:** `readAsARegion` goes. For a claim that says
   `closeRegionLoad` the closing line goes out until it is answered, three times at
   most, and then the job's own lines whatever came of it. `regionLoad.state` says what
   the contract says, and nothing is withheld because of `unanswered`.
4. **`clock.sync`, and an `acl.set` of this board's own key to 0,** run on a claim that
   says `login: none`.
5. **The way back after three silent jobs:** a count for each repeater in the store that
   keeps what was told, cleared by anything heard from that repeater.
6. **The repeater's clock** from the first console reply of a job that made no login
   (`noteRepeaterClock`).
7. **The restore** is as it is for a claim that asks for one. The report says which
   claims of meshmaster.dk's pile 4.66 still reach it.
8. **The job's log** says each of these in a few words. It is 2 048 bytes.
9. **RAM:** the report gives a V3's static RAM before and after. It is not more, but for
   deliverable 5's counts.
10. `docs/` where tasks 96 and 97 wrote, and `tests/fixtures/contracts-ahead/README.md`
    where it says what `JobResultReportLoginAfterSilence.json` is: what an older agent
    sends.

## Acceptance criteria

- [ ] A `none` `status` whose request is never answered ends `unreachable` after three requests and no login (the test's name).
- [ ] A `none` `cli` of `get name` that is never answered: three sends. Of `reboot`: one (the tests' names).
- [ ] The table: each line of the contract's left column may be repeated, and `reboot`, `password x`, `set prv.key x` and `setperm <another key> 0` may not (the test's name).
- [ ] An unanswered console line is followed by no closing line (the test's name).
- [ ] A claim with `closeRegionLoad` whose closing line is never answered: the job's own line still goes out, and the result says `unanswered` (the test's name).
- [ ] Three jobs with nothing heard, and the fourth tells the way back first. Two, and the third does not (the test's name).
- [ ] A `none` `cli` result carries `repeaterClockS` from its reply (the test's name).
- [ ] `clock.sync` and the removal of the own key run on `login: none` (the tests' names).
- [ ] A claim without `login` runs as before: every test that was there for one, unedited.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- The prefix of a console line with no login: task 103.
- `config.read` as thirty lines in one job, `password.set`, a guest pair's login.
- meshmaster.dk (its pile 4.66).
