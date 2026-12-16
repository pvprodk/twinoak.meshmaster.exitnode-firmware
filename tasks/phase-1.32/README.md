# Phase 1.32 — a V3's memory: where it went, getting it back, and a gate that counts a handshake

Written on 16 December. **Run this pile before 1.31**, whose tasks 88 and 89 add buffers
on a board that has no room for them today.

**What happened.** 16 December, on Risskov (FD9B, a Heltec V3), the day it took 0.7.13 and
MeshCore 1.19:

- after its restart, slot 1 closed for ten minutes: *gave way to the uplink, whose call
  dipped to 13552 free, under the floor of 16384*. Thomas: *"Nah, we good....if it
  continues to be a problem, we'll look at it again...."*
- an hour later, without a restart, both slots backing off with *transport error (esp
  0x0, tls -0x0000)* and `httpFailures` from 0 to 10. Jobs still ran. Thomas: *"The
  exitnode in Risskov dropped all observers again?"*
- Aarhus C and Grindsted, the same board on the same firmware and brokers, held both
  slots all the while.

**What the board said,** half a minute after a power-on (the board lost power on its way
to his computer, so this is a start and not the fault):

```
heap      free 38172, min ever 10828, largest block 24564; after the tls call 59144
memory    heltec_v3 opens 2 slot(s) while free heap >= 46176 (one slot 19468 + the uplink's dip 6228 measured + floor 16384 + margin 4096) and the largest block >= 17408 (now 39276 and 24564); …
stack     slot 1 task: 6144 bytes, the least ever free 1716
```

**And a quarter of an hour later,** both slots still up, two jobs run, no error counted:
`heap free 39896, min ever 10828, largest block 24564`, the uplink at 1 handshake for 25
calls with its last call from 39 884 to 33 652. So nothing leaks at rest. The shortage is
there from the start, and the least the heap has seen is still the start's.

**What that means.** `docs/observer.md` has this same board, on 2 November, at 120 392
free with no slot and 19 468 a slot: about 81 000 with two. It has 39 000, and its start
alone took it to 10 828, under the floor the gate exists to keep. So a handshake after
the start, a broker joined again or the uplink opening its connection again, begins from
too little. Risskov is the V3 that runs jobs and is told to call every 10 seconds, which
is probably why it met this first.

**What the reports already say.** A V3's static RAM was 55 104 bytes at the first build,
172 348 in phase 1.8 (about 2 November), 205 884 before task 78 and 222 740 after it
(0.7.9, 4 December). So about 50 000 bytes went between the day the gate's figures were
measured and 0.7.9, before MeshCore 1.19. Task 78's report said its own 16 856 would
leave *about 38 000 free* at a handshake and asked for a reading after an hour. Nobody
took one (phase 1.25's and 1.28's follow-ups, open since). 38 000 is what Risskov has at
rest.

**What is not known.** What 0.7.9 to 0.7.13 added, MeshCore 1.19 in it, and what of the
50 000 can come back.
MeshCore's tables have been `MAX_CONTACTS=350` and `MAX_GROUP_CHANNELS=40` since
September, so they are not what changed, but they are large.

**What he said.** *"We need to find a solution for this. We've also updated to meshcore
1.19 in the meantime, maybe it also uses more memory?"*

**Chosen by me, his to change before the run:**

- **Measure first.** Task 92 builds `v0.6.0`, `v0.7.12` and today's commit and says in
  bytes what each step cost, MeshCore 1.19's step among them. It changes nothing.
- **At least 30 000 bytes back on a V3** (task 93), from MeshCore's tables sized for an
  exit node, WiFi's buffers, Bluetooth out of the build, and this firmware's own static
  buffers. No feature goes.
- **A V3 that has room for one slot runs one and says so** (task 94), where today it
  opens two and loses them. With task 93's bytes it should hold two again.
- **Two new counters on the exit node's page,** `observerGaveWay` and `observerErrors`, so
  the next time is seen without a cable.
- **A rail** that fails the build whose static RAM grows by more than 1 024 bytes unless
  the same commit says so.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 92 | [where-a-v3s-memory-went](92-where-a-v3s-memory-went.md) | — | three builds compared symbol by symbol, MeshCore 1.19's cost as a number, what is taken at start, a `boot` line in `status`, a RAM rail in CI, a list for 93 |
| 93 | [a-v3-gets-memory-back](93-a-v3-gets-memory-back.md) | 92 | at least 30 000 bytes back on a V3, one commit and two figures per change |
| 94 | [one-handshake-at-a-time](94-one-handshake-at-a-time.md) | 92 | the uplink and the slots take turns at a handshake, a gate that asks for what a handshake takes, a slot that waits with its reason, two counters in the heartbeat |

```powershell
.\tasks\run-all.ps1 -Phase '1.32'
```

## Before the run (Thomas)

- **0.7.13's own pull request merged,** as before every pile after a release.

## Models

- **Opus**: 92, 93, 94.

## Afterwards (Thomas)

- **Read 92's first sentence:** what MeshCore 1.19 cost.
- **Release** (0.7.14), and merge the pull request it opens.
- **Risskov first,** on the cable, a quarter of an hour after its start: `status` (the
  `heap` and `boot` lines) and `get mqtt.status`. Free heap with both slots up should be
  about 30 000 over today's 39 000. Send the paste: it is the figure no session can make.
- **Leave it a day,** then `get mqtt.status` again and the two counters on its page.
- **Then pile 1.31.**

## Follow-ups

Review findings go into [FOLLOWUPS.md](FOLLOWUPS.md).
