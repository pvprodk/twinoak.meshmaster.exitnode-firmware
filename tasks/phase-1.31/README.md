# Phase 1.31 — the console from MeshMaster, the log followed, the key over USB, WiFi off on a cable

Written on 16 December.

**What was asked.** Thomas, 16 December, passing on four wishes of the owner of a
ThinkNode M7 (exit node 11):

- he had set `log.level debug` and `log.frames on` from MeshMaster and asked where the
  log is: *"He requested that these where visible inside meshmaster, possible?"*
- *"he said that he wished that meshmaster had a "remote console" for it....is that too
  much or?"*
- *"He also requested that he could retrive the privatekey via USB? I know you can do this
  on native meshcore and it is very nice to have when upgrading hardware. Can we make a
  task for that aswell? get/set prvkey"*
- *"He also requested that the M7 disables wifi and ble when ethernet is connected, do we
  already do that or need an extra task for that?"*

**What was found** (f685212, 0.7.13).

- The log's only sinks are the serial port and the 4 kB ring `dump` prints (`src/Log.cpp`).
  Nothing of it reaches the server, though the Settings tab sets both keys.
- Every report of the console takes a `Stream&` (`src/console/Console.h`), so what the
  port would print can be caught.
- The server already asks a board two things through the heartbeat's reply and takes the
  answer on a route of its own: an update and a setting (`agent/AgentLoop.h`).
- The identity is MeshCore's own file (`src/main.cpp` ~L186, ~L472–491). No command prints
  it or takes one.
- BLE is started by nothing. WiFi is never joined while the cable carries, but its driver
  runs from boot in station mode with sleep off, and `stop()` only disconnects
  (`src/net/WifiLink.cpp` ~L46–55, ~L122–131).

**What he said.** A console with free text was argued against (it holds `set wifi.*`,
`erase confirm` and `update slot`, and it would make a MeshMaster login a shell on every
board). Proposed instead: a fixed list of commands that only print, the log followed for
a limited time, a shorter interval while somebody is asking, and a restart. Thomas: *"yes,
we should add these."* The key: asked for in his words above. WiFi and BLE: he asked
whether a task is needed. Task 91 is the answer for WiFi, and its row can be dropped.

**Chosen by me, his to change before the run:**

- **The list answered for the server:** `status`, `mesh`, `server`, `jobs`, `sessions`,
  `errors`, `reboots`, `dump`, `update` (which only reads), `get`, `get mqtt.status`, and
  `reboot`. Not `wifi` (a scan that blocks) and not `discover.scopes` (it starts a sweep
  on the air).
- **`status` and `get` are sent as the cable prints them,** the WiFi network's name and the
  server's address among it. A secret is `set` or `unset` there as it always was.
- **The ring is 64 kB on a board with PSRAM** and stays 4 kB on a V3.
- **The key is `prv.key`,** as MeshCore spells it, and `prvkey` is understood too. A new
  key is used from the next restart.
- **`reboot` from the server is refused during an update and its trial.**

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 88 | [the-console-answers-meshmaster](88-the-console-answers-meshmaster.md) | — | a heartbeat member that lists what the board answers, an ask run into a buffer and posted, `reboot` after its answer was taken, the heap measured on a V3 |
| 89 | [the-log-is-followed](89-the-log-is-followed.md) | 88 | new lines posted after each heartbeat while the reply says `follow`, lines lost counted, a 64 kB ring where there is PSRAM |
| 90 | [the-private-key-over-usb](90-the-private-key-over-usb.md) | 88 | `get prv.key` and `set prv.key` on the cable only, interchangeable with MeshCore's, and how to move an exit node to a new board |
| 91 | [wifi-off-while-the-cable-carries](91-wifi-off-while-the-cable-carries.md) | — | an M7 on a cable with its WiFi driver stopped, and what Bluetooth costs the build, in the report |

```powershell
.\tasks\run-all.ps1 -Phase '1.31'
```

## Before the run (Thomas)

- **Pile 1.32 first, and its release on a V3.** Tasks 88 and 89 add buffers, and a V3 on
  0.7.13 has no room for them (Risskov, 16 December: 39 000 bytes free with both slots
  up, 10 828 at the least of its start).
- **That release's own pull request merged,** as before every pile after a release.
- **Nothing of meshmaster.dk has to be there first.** The shapes are in both piles' task
  files in the same words, the fixtures wait ahead if they must, and a server that does
  not know the member skips it.

## Models

- **Opus**: 88, 89, 90, 91.

## Afterwards (Thomas)

- **Release,** and merge the pull request it opens. A person starts every board's
  update.
- **With meshmaster.dk's pile 4.63 released:** the Console tab on Risskov. Ask for
  `status`, then `get mqtt.status`, and read *gave way* in it: a V3 is where the heap is
  tight (16 December, slot 1 closed for ten minutes after a restart).
- **Follow Risskov's log for ten minutes** at `debug` with `log.frames on`, then
  `get mqtt.status` again. The report of 89 has what to expect.
- **The key, on a spare board:** `get prv.key` on one, `set prv.key` on the other, `reboot`,
  and `status` shows the first one's identity. Keep the first one switched off meanwhile.
- **The M7's owner:** `status` should say WiFi is off. If he has a meter on the PoE port,
  the draw before and after is the figure nobody has.

## Follow-ups

Review findings go into [FOLLOWUPS.md](FOLLOWUPS.md).
