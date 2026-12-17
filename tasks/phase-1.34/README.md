# Phase 1.34 — the way home a flood proved, and a job that says its paths

Written on 17 December. **Run this pile after 1.33**: task 98 builds on task 97's table of
the ways back told.

**What was asked.** Thomas, 17 December: *"Could we get the inbound and outbound paths on
a job? Like this one: https://meshmaster.dk/jobs/83256"*. Then: *"I have a sneaky suspicion
that Nr. Snede isn't using the return path we think it is...either because it has forgotten
the path or something like that...."* Then a point passed on to him: *"Asymmetriske led:
efter et flood-login fortæller du vejen tilbage som forespørgslens sti vendt om. […] Gem
pkt->path og pkt->path_len fra flood-svaret, og brug dem i tellTheWayBack(), når du har
dem. Med en sti fra serveren kræver det, at serveren gemmer to stier fra discover: vejen
ud og vejen hjem."* And: *"And in addition to our previous issue, i'd like to log it on the
job! So its easier to see in the logs"*.

**What was found.**

- **Nr Snede uses the way back it is told.** Seven hours of the Kibæk exit node's own
  observer feed on MeshView: 44 replies from Nr Snede, all direct along 6933, eight of
  them heard straight from Nr Snede with `6933` still on them. None flooded. The loss on
  that route is on the air between the hop and Nr Snede, both ways.
- **The point about asymmetric links is right.** After a flood this firmware tells the way
  out reversed and throws the reply's own path away. Stock MeshCore tells the reply's own
  path. Task 98.
- **How often the two differ is not known,** because the way home was never recorded.
- **A job's log names no hop,** and the exit node hears its first hop relay each packet
  without saying so. Task 99.
- **A long job's log loses its start** (job 83256).

**Chosen by me, his to change before the run:**

- **After a flood, the reply's own path is the way home for the rest of that job,**
  unless its hashes are 1 byte wide (D-33).
- **A claim may carry `path.home`, and the server sends none yet.** meshmaster.dk's
  task 297 keeps the two paths and shows where they differ. Sending it is for when that
  has been seen: a pinned route is measured by traces that go home by the same hops.
- **A relay heard is evidence only.** Nothing waits or retries on it.
- **The job's log from 1 024 to 2 048 bytes,** if a V3's memory takes it.
- **Not in this pile:** the hash of each packet in the result, for the server to look up
  who else heard it.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 98 | [the-way-home-a-flood-proved](98-the-way-home-a-flood-proved.md) | — | a flooded reply's own path kept, told for the rest of the job and reported; `path.home` in a claim |
| 99 | [a-job-says-its-paths](99-a-job-says-its-paths.md) | 98 | `pathHome`, `pathHomeFrom` and `air` in the result, hops by name in the log, a log of 2 048 bytes |

```powershell
.\tasks\run-all.ps1 -Phase '1.34'
```

## Before the run (Thomas)

- Pile 1.33 has ended.

## Models

Both tasks: `claude-opus-5`.

## Afterwards (Thomas)

- A release, and each exit node updated by a person.
- meshmaster.dk's pile 4.65 shows what these results say. Until it is out, the job's log
  is where it is read.

## Follow-ups

`FOLLOWUPS.md`.
