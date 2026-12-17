# 88 — The console answers MeshMaster

**Depends on:** —
**Spec:** `src/console/Console.h` (`ConsoleHost` ~L22–66: every report takes a `Stream&`) and `Console.cpp` (`runLine` ~L134); `src/console/Parser.h` (the verbs ~L44–70); `lib/agent-core/include/agent/AgentLoop.h` (`IUpdateProvider` ~L373, `ISettingsProvider` ~L430; the reply's `pollIntervalS` ~L4 and `lib/agent-core/src/AgentLoop.cpp` ~L440); `lib/agent-core/include/agent/Envelopes.h` (`HeartbeatSettings` ~L152, `Heartbeat` ~L158); `src/settings/Reported.h` (a provider on this board ~L107); `src/update/Ask.h` (`holdsJobs` ~L37); `src/Health.h` (the reasons `reboots` keeps); `src/observer/Connection.h` (the gate ~L176–222) and `Connection.cpp` (`onUplinkCall` ~L326); `docs/console.md` (*Commands* ~L14–40); `docs/library.md` §9 and §9.1 (a fixture that waits); `test/test_envelopes`, `test/test_loop`, `test/test_settings_report`, `test/test_console_parser`; meshmaster.dk's `docs/dev/exit-node-settings.md` (the page this contract is modelled on; read-only).
**Size:** one long session.
**Model:** claude-opus-5

## Goal

Thomas, 16 December, for the owner of exit node 11, who had set `log.level debug` and
`log.frames on` from MeshMaster and found nothing to read there: *"he wished that
meshmaster had a "remote console" for it"*. To a fixed list of commands that only print,
and a restart: *"yes, we should add these."*

Everything the console prints is behind a cable today. The server already asks a board
two things through the heartbeat's reply and takes each answer on a route of its own: an
update and a setting. This task adds a third: **what would your console print for this
line**, for the lines of a list the board itself gives, and `reboot`.

It is not a console. There is no free text, nothing is parsed from the server, and
nothing that sets, erases, fetches or switches can be asked for.

## The contract

The same words are in meshmaster.dk's task 291 (pile 4.63). Where code or a fixture of
that repository says otherwise, stop and say so in the report.

**The heartbeat's `console`**, its last member (after `settings`):

```json
{"commands":["status","mesh","server","jobs","sessions","errors","reboots","dump","update","get","get mqtt.status","reboot"]}
```

`commands` is what this build answers when the server asks, as its console spells them and
in the order to offer them: at most 24, each at most 32 characters. A build that can be
asked writes the member. Its absence says *this board's console is its cable's*, and such
an exit node is never asked. The server keeps the newest member and forgets it when a
heartbeat comes without it. A member over a bound is refused by name (`console.commands`)
and the rest of the heartbeat is taken.

**The reply's `console`**, its last member (after `settings`):

```json
{"ask":{"id":31,"command":"status"}}
```

`ask` is in every reply to that exit node from the moment a person asked until the ask
ends, and the member is absent from every other reply. `command` is one of the board's own
`commands`, whole. One board has one ask at a time, and a person makes every one.

**While an ask is out, and for ten minutes after one ended, the reply's `pollIntervalS` is
15**, or the exit node's own working interval where that is shorter. Never for an agent
that proposes its own interval (D-55).

**The result**, `POST /agent/v1/console/{id}/result` on the agent's token:

```json
{"at":"2026-12-16T17:40:12Z","output":"firmware  0.7.14\r\nboard     heltec_v3\r\n","cut":false}
```

| | |
|---|---|
| `at` | when the command ran, by the board's clock |
| `output` | what the port would have printed for that line, byte for byte. At most 8 192 bytes; a board may send less |
| `cut` | `true` when the board had more than it sent. The output is then the first of it, except for `dump`, where it is the newest whole lines |

A command the board will not run for the server (it is not in its list, or something
stands in the way) is answered with one line that begins `error:`, as a refusal on the
console is.

| Answer | Meaning |
|---|---|
| 200 | taken, and the ask has ended |
| 404 | the ask is gone (it ended, or is not this exit node's): stop posting |
| 400 | a field over its bound, named: stop posting, nothing was stored |
| anything else | post the same result again at the next heartbeat's turn |

**The same `id` again is not run again.** The board keeps the result until one of the
first three answers and posts that, whatever the replies in between carry.

**`reboot`** is answered first (`output` is the one line `restarting`) and done when that
post was taken. A 404 means no restart.

**The server ends an ask by itself:** not in any reply within 10 minutes, *ran out*; in a
reply and not answered within 5 minutes, *no answer*. A result that arrives later is still
taken.

## Deliverables

1. **The library carries it and knows nothing of it.** `HeartbeatConsole` and its writer,
   the reply's member read, the result's writer and its route, and an `IConsoleProvider`
   beside `ISettingsProvider`, in that file's own manner: the loop carries the member, the
   ask and the result, and decides none of them. A consumer that gives no provider sends
   the heartbeat it sent before, byte for byte (`test/test_envelopes`, `test/test_loop`).
2. **One list, read twice.** A table in `src/` of the commands answered for the server:
   `status`, `mesh`, `server`, `jobs`, `sessions`, `errors`, `reboots`, `dump`, `update`,
   `get`, `get mqtt.status`, `reboot`. The heartbeat's `commands` is that table, and the
   ask is matched against it whole, after trimming and by nothing cleverer. A test holds
   that every row prints and writes nothing (`reboot` apart), and that each of these gets
   the refusal line: `set …`, `get <a key>`, `erase confirm`, `update slot`, `update fetch 1`,
   `update apply`, `update back`, `wifi`, `discover.scopes`, `help`, the empty line, and a
   row with anything after it.
3. **The same reports, into a buffer.** The provider calls the `ConsoleHost` functions the
   console calls, with a bounded in-memory `Stream`. No report is edited and none learns
   who asked. Since pile 1.32 a board's static RAM is held by a rail and the uplink's
   calls share one buffer (`g_replyBody` in `AgentClient.cpp`, task p1.32-93's report for
   why that is safe): the capture uses a buffer that already exists where no call is in
   flight, and a new one is recorded in `tools/ram-figures.json` with its reason in the
   same commit. `get` prints a secret as `set` or `unset`, as on the
   cable, and a test reads the captured bytes for the values of every `Secret` key.
4. **Run from the provider's own loop,** not from inside the heartbeat (`AgentLoop.h`'s
   note on `onSettingsReply`), and never while a job is in flight: an ask waits for the job
   to end. One ask at a time; the same `id` again is not run again and the kept result is
   posted instead.
5. **`dump` for the server** is the newest whole lines that fit the bound, with `cut` when
   the ring held more.
6. **`reboot`.** The result is posted first, and the board restarts when that post was
   taken. A 404 restarts nothing. Refused with a line saying which, while an update's ask
   is in hand (`holdsJobs`) or a trial is running. `reboots` afterwards says *asked for
   from MeshMaster*, a reason of its own beside *asked for on the console*.
7. **Two log lines per ask** at info, the ask and what it came to (`console: status asked
   for by the server (ask 31)`, `… answered, 1 204 bytes`), and never a byte of the output.
8. **The heap, measured on a Heltec V3** with both observer slots up, on a board at this
   commit: the lowest free heap across an ask of `get`, of `status` and of `dump`, as
   `onUplinkCall` reads it, and whether a slot gave way. If the contract's 8 192 bytes
   cannot be posted with the floor of `Connection.h` kept, this board's own bound is
   smaller and `cut` says so. The figures and the bound chosen go in the report. Without a
   board at hand: the sizes by arithmetic, and the measurement in *Not verified here*.
9. **Fixtures**: `HeartbeatConsole.json`, `AgentHeartbeatConsole.json`, `ConsoleReply.json`,
   `ConsoleAsk.json`, `HeartbeatReplyConsole.json`, `ConsoleResult.json`, from
   `tests/fixtures/contracts` if meshmaster.dk's pile 4.63 has put them there by this run,
   and ahead otherwise (`docs/library.md` §9.1).
10. **Docs**: `docs/console.md` gets *Asked from MeshMaster* (the list, what is refused and
    why, `reboot`'s order); `docs/library.md` the provider; `README.md` one paragraph;
    `CHANGELOG.md`.

## Acceptance criteria

- [ ] A heartbeat from a consumer with no provider is byte for byte what it was (the tests' names).
- [ ] An ask goes from the reply to a posted result for each command of the list, and the output is the bytes the same report writes to a `Stream` (the test's name).
- [ ] Every line of deliverable 2's refused list is answered `error:` and runs nothing (the test's name).
- [ ] The same `id` in three replies runs once; a result answered 503 is posted again and not run again (tests).
- [ ] `reboot`: no restart before a 200, none on a 404, none while an update is in hand (tests, behind the platform's seam).
- [ ] No secret's value is in a captured `get` (the test's name).
- [ ] The report has deliverable 8's figures, or names them under *Not verified here*.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Free text from the server, and any command that sets, erases, fetches or switches.
- The log followed (task 89). The private key (task 90), which this list keeps off the server by not naming it.
- The server's half and its page (meshmaster.dk, pile 4.63).
- The .NET agent and the Walter.
