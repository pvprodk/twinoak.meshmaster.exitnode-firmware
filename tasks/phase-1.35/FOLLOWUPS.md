# Phase 1.35 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas, with the M7's owner] Exit node 11 on 0.7.17:** its update log after the
  trial, passed or rolled back.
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
