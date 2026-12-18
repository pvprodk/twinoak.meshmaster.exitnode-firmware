# Phase 1.35 — an M7 on a cable that starts again, and an M7 that builds on Windows

Written on 18 December.

**What happened.** v0.7.16 was released that evening. Exit node 11, a ThinkNode M7 on PoE,
took it and gave it back. Its own update log, as Thomas pasted it:

```
2026-12-18 22:38:01 fetching: 0.7.16+f22bb2c, 1533792 bytes
2026-12-18 22:38:23 switching: 0.7.15+78323df to 0.7.16+f22bb2c, 1533792 bytes, in app1
2026-12-18 22:38:25 proving: on trial for 10 min; a reset ends it and the bootloader undoes it
2026-12-18 22:38:36 rolling-back: restarted during the trial (Panic / exception reset)
2026-12-18 22:38:36 restored: 0.7.15+78323df running
```

The trial did what it is for: the board is on 0.7.15 and running.

**What he said.** *"The M7 did not get the firmware […] ideas?"* And to a serial log of
the panic: *"The device is physical out-of-reach, so not possible to do a usb check
easily...i'll rather just test a new firmware"*.

**What was found, from the code and not from the board.**

- Task 91 of pile 1.31 (in 0.7.16) no longer starts the WiFi driver on a board whose
  cable carries from boot. With the driver, the Arduino core's own network events went
  too: their task, their queue and their event group are made by `tcpipInit()`, which
  only the WiFi side and the core's own Ethernet class call. The CH390 library starts
  the network stack itself and does not.
- The uplink is `WiFiClientSecure`. It resolves the server's name with the core's
  `hostByName`, whose DNS callback sets a bit on that event group. With no group that is
  `assert failed: xEventGroupSetBits … (xEventGroup)`: a panic at the first heartbeat,
  seconds after boot. arduino-esp32's issue 4457 is the same words from another board.
- A Heltec always starts the driver, and so does an M7 with no cable. Only an M7 whose
  cable carries from boot is hit, and exit node 11 is the one there is.
- Task 91's report had the sentence: *a board whose cable carries from boot makes none of
  them*. Neither it nor its reviewer asked what else needed them.
- 0.7.16 also carries pull request 123, the LR1110 restarting receive when its poll finds
  a header error. Read after the release: nothing in it that could panic was seen.

**Chosen by me, his to change before the run:**

- **Task 91's saving stays.** The core's events are started without the WiFi driver. The
  other cure, starting the driver at boot as 0.7.15 did and stopping it ten seconds
  later, is the proven boot, and puts back most of what 91 took out.
- **The board's own trial is the test.** Nothing here can be seen on hardware first: a
  release, the update pressed by a person, and ten minutes say it. If it comes back
  again the reading was wrong, and the first follow-up is what gets the reason out of a
  board nobody can reach.
- **Task 101 rides along:** the M7's build on Windows, broken since pull request 114 and
  found by task 91's session. Strike its row if this pile should be one task.
- **`tasks/run-all.ps1` takes task numbers of three digits** since this pile was written
  (its row pattern, `\d\d` to `\d{2,3}`, as meshmaster.dk's has it). Changed by me with
  the pile, because 100 is the next number.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 100 | [the-uplink-does-not-need-the-wifi-driver](100-the-uplink-does-not-need-the-wifi-driver.md) | — | the core's network events started at boot on every board, a list of what else the driver gave, a rail |
| 101 | [the-m7-builds-on-windows](101-the-m7-builds-on-windows.md) | — | `pio run -e thinknode_m7` green on this machine outside the container |

```powershell
.\tasks\run-all.ps1 -Phase '1.35'
```

## Before the run (Thomas)

- The release's own pull request for v0.7.16 is merged (`VERSION` says 0.7.17 on
  `master`), or the pile stops at its first task as pile 1.31 did at 88.

## Models

Both tasks: `claude-opus-5`.

## Afterwards (Thomas)

- A release, 0.7.17.
- Exit node 11 updated by a person. Its update log says the rest: the ten minutes of
  trial passed, or the same lines again.
- A Heltec may take 0.7.16 or 0.7.17 alike: nothing of this changes one.

## Follow-ups

`FOLLOWUPS.md`.
