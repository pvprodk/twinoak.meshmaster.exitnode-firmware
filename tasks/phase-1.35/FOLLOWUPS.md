# Phase 1.35 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [x] **[Thomas, with the M7's owner] Exit node 11 on 0.7.17:** its update log after the
  trial, passed or rolled back. **Passed, 19 December:** fetched at 09:47:57 in 24
  requests, on trial at 09:48:22, *committing: mesh, the link and the clock, and a
  heartbeat answered 28 s into the trial* at 09:48:50. Read on its Firmware tab.
- [ ] **[later] A panic's own words, kept across the restart.** Today a board that panics
  says *Panic / exception reset* and nothing more, and exit node 11 cannot be reached with
  a cable. The reason, the address and the first of the backtrace kept in memory that
  survives a reset, shown by `reboots` and sent with the next heartbeat. Offered to Thomas
  on 18 December. If 0.7.17 comes back too, this is the next task and not a later one.
- [ ] **[Thomas] Pull request 123 went out in 0.7.16 unreviewed.** Read on 18 December
  after the release: a restart of receive inside the radio's poll, no fault seen. Its own
  comment says pull request 114's mask alone did not stop the damaged frames (12 of 14
  adverts under -12 dB still failed on 0.7.15).
- [ ] **[Thomas, when a cable is at hand] WiFi coming back after the cable is pulled** on
  an M7: still not seen on a board (pile 1.31's follow-ups).

## Review of 100 and 101 (19 December, from the reports; the code was not read)

Both merged (#126, #127), every acceptance box ticked. Released as v0.7.17 on 19
December, and **the board answered**: exit node 11 took it and passed its trial, as the
item above says.

- [x] **The reading held, at the pinned core** (100): `wifi_dns_found_callback` sets a bit
  on the event group with no check (`WiFiGeneric.cpp:1556`), only
  `_start_network_event_task()` makes the group, and the uplink's one `WiFiClientSecure`
  is the only thing of this firmware that goes that way. The clock, the observer and the
  console do not. Recorded.
- [x] **The cure is one call,** `tcpipInit()` in `WifiLink::begin()` outside the guard,
  with a rail that reads brace depth, and a second rail that fails on another
  `new WiFiClientSecure(` or `WiFi.hostByName(` anywhere (100). Recorded.
- [x] **The M7's forced include is a relative path** and the M7 builds on this machine
  outside the container (101). `pio run -v` still fails here for a reason of
  PlatformIO's own; not ours. Recorded.
- [ ] **[Thomas, with the M7's owner] Still not seen on that board:** `status` with the
  cable carrying and WiFi off, the heap at the `wifi` boot mark, and what the PoE port
  draws (100's and 91's *Not verified here*).

## Found on a board, 19 December: a V3 on 0.7.13 that could not fetch

- [ ] **[next] Risskov refused 0.7.17 twice,** each time *cost 53 request(s) for 25
  range(s), which is all one file*: nearly every request stopped part-way through its 64
  kB, and the bound (twice the ranges and three more) ran out. The server had sent each
  range whole, and the M7 fetched the same release in 24 requests. **A power cycle and a
  third try, and it took the update.** So a fresh heap cured it, which points at memory on
  0.7.13 (the release 33 kB short on a V3), though no line of the failed tries was read.
  Two things for a task: a request that brought bytes should not cost what one that
  brought none costs; and a board that cannot fetch should be able to restart itself
  before it tries again. Neither helps a board until it runs the cure.
- [ ] **[Thomas] Aarhus C refused the same way, twice** (19 December, 10:33 and 10:37 by
  the board's journal as MeshMaster shows it; the same line to the number). **Grindsted,
  the same board on the same 0.7.13, took 0.7.17 untouched** in under a minute at 10:31.
  So it is the one board's heap and not the release. Aarhus C wants a power cycle and the
  update asked for as soon as it is online: 0.7.13 has no restart from MeshMaster (its
  only one is the health restart, twelve unanswered server calls over ninety minutes).
- [ ] **[next] Why a range stops, as far as the code says** (0.7.13; not seen on a board).
  `sdkconfig.defaults` has `CONFIG_MBEDTLS_DYNAMIC_BUFFER=y`, so each TLS record's receive
  buffer is one allocation of up to 16 kB and its header. A heap whose largest block is
  smaller takes the small records and loses the connection at the first full one, and the
  next request pays a handshake: a failing try spent 2.4 s a request (127 s for 53), a
  good one moves 64 kB in about 2 s on one connection. **The refusal for a spent bound
  says the cost and not the last stop's words** (*client …, tls …, block …*), the one
  thing that would have settled it from MeshMaster. It should carry them.
