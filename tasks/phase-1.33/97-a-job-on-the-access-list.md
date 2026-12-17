# 97 — A job on the access list

**Depends on:** 96
**Spec:** `lib/agent-core/src/JobRunner.cpp` (`tellTheWayBack` ~L203, `tellTheWayBackIfOwed` ~L236, `noteReplyRoute` after it, `loginMaterial` ~L394, `loginOnce` after it, `ensureSession` ~L561, `probeReachable` after it, `request` ~L715, `cliLine` ~L799, `adminSession` ~L829, `readOwnEntryLevel` ~L883, `restoreAcl` ~L1001 and its callers ~L1849, ~L2101, ~L2584); `lib/agent-core/include/agent/LoginSequence.h` (`loginMaterialFor` ~L93); `lib/agent-core/include/agent/Sessions.h` (`samePathAs` ~L49, `kMaxSessions` 4, `kLifetimeMs` 600 000); `lib/agent-core/src/JobEnvelopes.cpp` (the claim's `credential` ~L317–335, the result ~L503–532) and `lib/agent-core/include/agent/JobEnvelopes.h` (`ClaimedJob` ~L82–104, `guestIsEnough` ~L222); `lib/agent-core/src/Envelopes.cpp` (the heartbeat ~L77–250); `src/console/Parser.cpp` (`sessions` ~L86); `src/mesh/AgentMesh.cpp` (every timestamp is `getCurrentTimeUnique()`: the login ~L487, `sendCli` ~L527); MeshCore at the pin, `.pio/libdeps/heltec_v3/MeshCore/examples/simple_repeater/MyMesh.cpp` (`handleLoginReq` ~L104–152: a blank password is the access-list lookup alone; `onPeerDataRecv` ~L795–850: a request is answered to any entry with a newer timestamp, a console line runs for admin only, the reply goes direct where the entry holds an out path and flooded where it holds none) and `src/helpers/ClientACL.cpp` (`load` and `save`: level, out path and shared secret come back from flash, a guest's entry does not); `test/test_runner`, `test/test_rotation_probe`, `test/test_envelopes`, `test/test_contract_fixtures`, `test/support/FakeMesh.h`; `docs/library.md`, `docs/console.md`.
**Size:** one long session.
**Model:** claude-opus-5

## Goal

A man who keeps statistics on the Danish mesh, 15 December: *"TwinOak-exits'ene sender
60–100 i døgnet pr. repeater, direkte og over ca. 1 hop, men logger ind før næsten hver
forespørgsel."* Thomas: *"I thought we had setup ACLs exactly to avoid this?"* and, 17
December, of a console line that failed through an exit node: *"can't we just reuse that
ACL to do the command? If we already have the association, we could assume we have an
ACL?"*

He is right about the repeater. An entry of the access list is kept in flash with its
level, its shared secret and its out path, and a request from that key is answered with
no login at all. A console line is run for a key at admin, login or not. What logs in
is this firmware: `ensureSession` opens a session before every job unless one under ten
minutes old is held, and a way back is told before each try of it. A read with no
session held is three packets out where one would do.

After this task a job the server marks `login: none` sends its request or its line and
nothing before it. The server marks it only for an agent that says it can, so an exit
node with this firmware and a server without task 296 behaves exactly as today.

## The contract

The same words as meshmaster.dk's task 296.

**An agent that can run a job on the access list says so** in its heartbeat, `true` or
absent:

```json
{"accessList":true}
```

**A claimed job may say `login`**, beside its `credential`. One value, or absent:

```json
{"login":"none","credential":{"acl":3}}
```

The server says `none` only to an agent that says `accessList`, only for a pair whose
granted level meets the job's need, and not on the one job a day whose login it wants for
the repeater's clock and the entry's level:

| Job | Level it needs (MeshCore: read-only 1, read-write 2, admin 3) |
|---|---|
| `status`, `telemetry`, `neighbours` | 1, 2 or 3 |
| `config.read`, `config.apply`, `cli`, `advert.request`, `reboot` | 3 |
| `acl.set`, `password.set`, `clock.sync`, `discover`, `route.flood`, `trace` | never said: these run as before |

**What the agent does with a claim:**

| The claim | The agent |
|---|---|
| `login` is `none` | no login and no session. The first request or line goes out at once. At level 3 no restore line follows, because nothing was raised |
| no `login`, class `admin`, `acl` 3, no password | a blank login. Answered at admin, the job runs and no restore line follows. Answered below admin, `unauthorized` with `loggedInAs` |
| anything else | as before |

A claim that says `none` with a level under the job's need ends `unauthorized` and sends
nothing.

**When the first request or line of a `none` job is not answered** after its tries, the
agent makes one blank login to learn why:

| The login | Then |
|---|---|
| answered at a level that meets the need | the request, or a line that only asks, once more. A line that changes something is not sent twice (the closing line of a region load has its own rule) |
| answered below the need | `unauthorized`, with `loggedInAs` |
| not answered | `unreachable` |

**A `none` job's result says `login`:** `none`, or `afterSilence` when that check was made.
A job that logged in as before has no such member.

**The way back on a `none` job is told when it is owed:** before the first send to that
repeater along that path since the exit node started, before the first send after a reply
came flooded, and with the blank login after a silence. Not otherwise.

**For a pair at level 3 and an agent that says `accessList`, no admin password is put in a
claim** of the jobs in the table's second row.

## Deliverables

1. **The heartbeat says `accessList`.**
2. **`login` in a claim** is read into `ClaimedJob`. A value other than `none` is as if
   absent.
3. **A `none` job logs in nowhere:** `ensureSession` and `adminSession` open and reuse no
   session for it, and the first send is the job's own. A `none` claim under the job's
   need ends `unauthorized` before anything is sent.
4. **A blank login at admin:** class `admin`, `acl` 3 and no password logs in with no
   secret (`loginMaterialFor`, which answers `nullptr` there today), and anything below
   admin in the reply is `unauthorized`.
5. **No restore where nothing was raised:** `restoreAcl` sends no `setperm` after a job
   that made no password login. Its three callers stay.
6. **The way back, when owed.** A fixed table of the repeaters this exit node told a way
   back to since it started, by key and path, the oldest replaced. The report gives its
   size in bytes and the RAM rail holds it. A reply that came flooded makes the next send
   to that repeater owe one, as `noteReplyRoute` does inside a job today.
7. **The check after a silence** as the contract has it, on `readOwnEntryLevel`'s blank
   login or `probeReachable`'s, whichever leaves one rule. Task 96's check for a region
   load comes after it, on its own condition.
8. **The result says `login`** for a `none` job, and `loggedInAs` only where a login was
   answered.
9. **`sessions`** on the console lists the way-back table beside the sessions.
10. **The report says about timestamps:** with no login between them, every send to one
    repeater must carry a later timestamp than the last, across a restart too. How far
    ahead of the clock `getCurrentTimeUnique()` can run in the busiest job, and what a
    restart inside that margin does to the next request. If it can lose one, the report
    says so and stops: the cure is a decision.
11. **Jobs that are not marked `none` are untouched,** way back before each login included.
    A test holds a claim of today's shape to today's sends, packet for packet.
12. **Fixtures** of the heartbeat member, the claim member and the result member in
    `test/test_contract_fixtures`. `docs/library.md`, `docs/console.md`, `CHANGELOG.md`
    and a release note.

## Acceptance criteria

- [ ] A `status` marked `none` at level 1 sends one packet, the request, to a repeater it has told a way back to (the test's name).
- [ ] The first such job after a start sends the way back and the request, and the second the request alone (the test's name).
- [ ] A `cli` marked `none` at level 3 sends its line and no login, no password is read, and no `setperm` follows (the test's name).
- [ ] A `cli` marked `none` at level 2 sends nothing and ends `unauthorized` (the test's name).
- [ ] Class `admin`, `acl` 3, no password, no `login`: a blank login, the line, no `setperm` (the test's name).
- [ ] A `none` request unanswered, the blank login answered at the level: the request once more, result `afterSilence` (the test's name).
- [ ] The same, login answered at guest: `unauthorized`, `loggedInAs` guest (the test's name).
- [ ] The same, login unanswered: `unreachable` (the test's name).
- [ ] A `none` line that changes something, unanswered, login answered at admin: the line is not sent a second time (the test's name).
- [ ] A reply that came flooded: the next job to that repeater tells the way back first (the test's name).
- [ ] A claim of today's shape sends what it sent before this task (the test's name, deliverable 11).
- [ ] The report has deliverable 10's figures and the table's size.
- [ ] The report's *Not verified here* has: an hour of reads on a board against a repeater at level 1, counted on the air; a console line at level 3.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Which jobs the server marks, the daily login, a pair at level 3: meshmaster.dk's tasks
  295 and 296.
- `acl.set`, `password.set`, `clock.sync`, `discover`, `route.flood`, `trace` and the
  guest class.
- The session's ten minutes and its four slots.
- Telemetry pushed by the repeater (MeshCore 1.19's subscribe).
