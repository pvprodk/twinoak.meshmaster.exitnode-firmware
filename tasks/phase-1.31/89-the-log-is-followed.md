# 89 — The log is followed

**Depends on:** 88
**Spec:** `lib/agent-core/include/agent/LogRing.h` (the whole file: `kCapacity` 4 096, `lines()`, `dropped()`, `forEachChunk`) and `Log.h`; `src/Log.cpp` (`serialLogSink`); task 88's `IConsoleProvider` and its fixtures; `lib/agent-core/include/agent/Credentials.h` (~L10–20: a password is `*` where the line is formatted, before any sink); `src/mesh/AgentMesh.h` (~L27, what `log.frames on` prints); `src/platform/TlsHeap.cpp` (what goes to PSRAM); `src/observer/Board.h` (which boards have PSRAM) and `Connection.h` (the gate ~L176–222); `docs/console.md` (`dump` ~L29, the log ~L137–150); `test/test_buffers`, `test/test_credentials`.
**Size:** one session.
**Model:** claude-opus-5

## Goal

The owner of exit node 11 set `log.level debug` and `log.frames on` from MeshMaster's
Settings tab and asked where to see the log. Thomas, 16 December: *"He requested that
these where visible inside meshmaster, possible?"*

The log goes to the serial port and to a 4 kB ring in RAM, and nowhere else. After task 88
`dump` can be asked for once. This task lets a person **follow** it: while the server's
reply says so, the board sends its new lines after every heartbeat, and stops when the
reply stops saying it.

It is not a stream that is always on. A board nobody follows sends nothing.

## The contract

The same words are in meshmaster.dk's task 293 (pile 4.63). Where code or a fixture of
that repository says otherwise, stop and say so in the report.

**The heartbeat's `console` gains `log`**: `true` from a build that can follow its log,
absent from any other.

```json
{"commands":["status","dump","reboot"],"log":true}
```

**The reply's `console` gains `follow`**: `true` in every reply while a person is following
that exit node's log, absent otherwise, with or without an `ask` beside it.

```json
{"follow":true}
```

While `follow` is on, the reply's `pollIntervalS` is 15 by the rule an ask has.

**The log**, `POST /agent/v1/console/log` on the agent's token, after a heartbeat whose
reply said `follow` and at no other time:

```json
{"at":"2026-12-16T17:40:12Z","run":2863311530,"first":1841,"lost":12,"text":"[17:39:58] D sample line one\r\n[17:40:01] I sample line two\r\n"}
```

| | |
|---|---|
| `run` | a number the board picked when it started (unsigned, 32 bits), the same until it restarts |
| `first` | the number of the first line of `text`, counted from 1 since the board started |
| `lost` | lines the ring overwrote before they could be sent, since the last post of this run that was taken, or since following began |
| `text` | whole lines, oldest first, as the port printed them. At most 8 192 bytes; a board may send less |

Following starts at the oldest line the ring holds. What does not fit one post goes in the
next, at most four posts after one heartbeat. A reply without `follow` ends it: the board
posts nothing more and forgets where it was.

| Answer | Meaning |
|---|---|
| 200 | taken: the next post starts after these lines |
| 409 | nobody is following: stop, as if the reply had said so |
| 400 | a field over its bound, named: these lines are dropped and counted as lost |
| anything else | the same lines again at the next turn while the ring still holds them; what it no longer holds is counted in `lost` |

The server keeps 256 kB of text per exit node, oldest posts out first, and ends a follow by
itself 30 minutes after a person started it.

## Deliverables

1. **The ring's size is the board's.** 4 096 bytes of static RAM on a board without PSRAM,
   as now, so a V3's figure in `tools/ram-figures.json` does not move for it. On a board with PSRAM (Heltec V4, ThinkNode M7) 64 kB taken from PSRAM at start,
   and 4 096 static with one warn line if that cannot be had. `LogRing` stays
   host-portable: it is handed its storage. `dump` on the cable prints what the ring
   holds, and `docs/console.md` says how much that is on each board.
2. **`run`**, picked once at start through the platform's seam (a host test hands one in),
   and the line count the ring already keeps as `first`.
3. **Following.** From the first reply that says `follow`: posts of whole lines from the
   oldest line held, a cursor that moves on a 200, `lost` from what the ring overwrote
   past the cursor, at most four posts after one heartbeat, and nothing at all once a
   reply comes without `follow` or a post is answered 409. A restart begins again from
   nothing, with a new `run`.
4. **A job is never kept waiting for a post.** The posts take their turn in the pass after
   the claim's work, and the report says where.
5. **A post writes no log line when it is taken,** at any level, and the heartbeat's own
   debug line is not written twice for it. One warn line when a follow starts failing and
   one info line when it is taken again. Otherwise a board at `debug` would follow its own
   following. A test runs a follow at `debug` for a hundred turns with nothing else
   happening and holds the ring's line count.
6. **`log: true`** in the heartbeat's `console` from this build.
7. **What is sent is what the ring holds,** from the ring and from nowhere else. A rail in
   `test/test_credentials`' manner: the file that builds a post includes no header of the
   mesh, of the settings store or of the credentials. A test puts a login frame's line
   through `log.frames on` and reads the post for `*` where the password was.
8. **The heap, measured on a Heltec V3** with both observer slots up, `log.level debug` and
   `log.frames on`, followed for ten minutes: the lowest free heap of an uplink call as
   `onUplinkCall` reads it, whether a slot gave way, lines sent and lines lost. The size
   of a V3's post is chosen from that, under the contract's bound, and both go in the
   report. Without a board: by arithmetic, and the measurement in *Not verified here*.
9. **Fixtures**: `ConsoleLog.json`, and the two members with `log` and `follow`, from
   `tests/fixtures/contracts` or ahead (`docs/library.md` §9.1).
10. **Docs**: `docs/console.md` (*Followed from MeshMaster*: what is sent, what `lost`
    means, why a V3 loses more), `README.md`, `CHANGELOG.md`.

## Acceptance criteria

- [ ] A board whose replies never say `follow` posts nothing to the route (test).
- [ ] Lines 1..n arrive once each and in order across posts answered 200, 503 and 200; a wrapped ring gives `lost` equal to the lines that were overwritten (tests, with the counts).
- [ ] A reply without `follow`, and a 409, each end it; a later `follow` starts from the oldest line held (tests).
- [ ] Deliverable 5's test: the line count does not grow.
- [ ] On the native build of a board with no PSRAM the ring is 4 096 bytes and static; with PSRAM, 64 kB and not from the internal heap (the test's name, behind the seam).
- [ ] The rail of deliverable 7 fails on a planted include.
- [ ] The report has deliverable 8's figures, or names them under *Not verified here*.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- A log sent when nobody follows, and a log kept through a power cut.
- Any change to what a line says or to what `log.frames on` prints.
- The server's half and its page (meshmaster.dk, task 293).
