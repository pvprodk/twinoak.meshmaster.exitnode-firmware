# Phase 1.33 — a region load that is closed, and jobs on the access list without a login

Written on 17 December. **Run this pile after 1.31**: both touch the heartbeat and the
job runner.

**What was asked.** Thomas, 17 December, of console lines that fail through exit nodes
(job 83145 and others): *"I THINK we have an issue here, where we do a login, even though
we already have a valid ACL on the target repeater....can't we just reuse that ACL to do
the command? If we already have the association, we could assume we have an ACL?"* Of
Ebeltoft: *"it does not respond to ANY cli commands.... so even "ver" does not give
anything back..."* And to writing up both: *"yeah, and also the tasks for using acl when
possible to avoid login"*.

**What was found.**

- **Ebeltoft is in region-load mode** since job 51688 (29 November, 19:33 UTC), a
  `config.apply` of its regions whose closing blank line was lost. This firmware sends
  that line once. Every console line since has been read as a region name. Task 96.
- **The login is ours, not the repeater's.** A repeater answers a request from any key in
  its access list, and runs a console line for a key at admin, with no login. This
  firmware logs in before every job unless a session under ten minutes old is held.
  Task 97.
- **Today's grants are read-only or read-write.** A console line needs admin. So a line
  can only go without a login for a pair granted at admin, which no pair is today.
  meshmaster.dk's task 295 lets a person choose it.
- Nollund, Brædstrup and Tophøj never had an apply. Their lines fail on weak routes
  (logins answered as seldom as 3 of 12), which this pile does not cure. One packet in
  place of three helps a little.

**Chosen by me, his to change before the run:**

- **The closing line three times at most,** and also after any console line that went
  unanswered in a job the repeater otherwise answered. That finds an open load without
  the server knowing of it. It would also end a load a person is typing in the app at
  that moment.
- **The server decides which job goes without a login** (`login: none` in the claim), and
  only for an agent whose heartbeat says it can. So either repository can be released
  first and nothing changes until both are out.
- **One login a day per pair stays,** the server's choice, for the repeater's clock and to
  see the entry's level.
- **After a silence, one blank login** to tell *off the air* from *entry gone*. No worse
  than today, where every job has one.
- **`acl.set`, `password.set`, `clock.sync`, `discover` and `route.flood` keep their
  logins.** The clock's job reads the repeater's clock from its login.

## Order and dependencies

| # | Task | Depends on | What it leaves behind |
|---|---|---|---|
| 96 | [a-region-load-is-closed](96-a-region-load-is-closed.md) | — | the closing line sent until answered, a claim that asks for it first, a check after an unanswered line, `regionLoad` in the result |
| 97 | [a-job-on-the-access-list](97-a-job-on-the-access-list.md) | 96 | `accessList` in the heartbeat, `login: none` run with no login, a blank login at admin, no restore where nothing was raised, the way back only when owed |

```powershell
.\tasks\run-all.ps1 -Phase '1.33'
```

## Before the run (Thomas)

- Pile 1.31 has ended: its task 88 waits on the 0.7.14 release's pull request (#111), and
  89 to 91 have not run.

## Models

Both tasks: `claude-opus-5`.

## Afterwards (Thomas)

- A release, and each exit node updated by a person.
- meshmaster.dk's pile 4.64 is the other half. Until it is out, the only change on the
  air is task 96's.
- Ebeltoft does not have to wait for any of this: one space sent as a command from the
  app closes its load (`OK - loaded N regions`), then its regions applied again, or a
  `reboot`.

## Follow-ups

`FOLLOWUPS.md`.
