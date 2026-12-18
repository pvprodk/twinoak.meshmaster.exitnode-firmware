# Phase 1.34 — follow-ups

Items for a later task of this phase are tagged with it. Only the reviewer ticks an item.

- [ ] **[Thomas, after the release] A flood to a repeater two hops away,** and the reply
  after it seen on MeshView coming home by the path told: task 98's *Not verified here*.
- [ ] **[Thomas, after the release] One job's `air` beside MeshView** for the same minutes:
  task 99's *Not verified here*.
- [ ] **[next] The way home's two waiting fixtures, synced and compared.**
  `DiscoverResultPathHome.json` and `ClaimedJobPathHome.json` were written from the
  contract's text while meshmaster.dk's task p4.65-297 sat uncommitted in the clone beside
  this one, so nothing generated them. When 297 lands on that `master`, run
  `tools/sync-fixtures.ps1 -Commit master`, hold the copied bytes against these two, point
  the tests at the copied tree and delete these - and if no claim fixture is generated,
  say so and keep `ClaimedJobPathHome.json` where it is. It rides with the seven the
  earlier piles still owe (`tasks/phase-1.31/FOLLOWUPS.md`, `tasks/phase-1.33/FOLLOWUPS.md`).
- [ ] **[later] The hash of each packet in the result,** so the job's page can list who
  else heard it.
- [ ] **[later] `path.home` in the claims of a pinned route,** once it is known how often
  the way home differs, and what the survey's traces then go home by.
