# 96 — A region load is closed

**Depends on:** —
**Spec:** `lib/agent-core/src/ConfigApply.cpp` (`kRegionLoadTerminator` ~L12; the two places the closing line goes out, ~L246–272, both `retry = false`) and `lib/agent-core/include/agent/ConfigApply.h` (the comment ~L14–27, `escape` ~L71 and ~L147); `lib/agent-core/src/JobRunner.cpp` (`exchange` ~L657, `nextCliPrefix` ~L741, `cliLine` ~L799, `restoreAcl` ~L1001, `runConfigApply` ~L1911, `runCli` ~L1935, and every other caller of `cliLine`); `lib/agent-core/src/JobEnvelopes.cpp` (the claim ~L305–335, the result ~L503) and `lib/agent-core/include/agent/JobEnvelopes.h` (`ClaimedJob` ~L82); MeshCore at the pin, `.pio/libdeps/heltec_v3/MeshCore/examples/simple_repeater/MyMesh.cpp` (`startRegionsLoad` ~L1283, `handleCommand` ~L1335–1367, and ~L830: a console line whose timestamp equals the last one is a retry and is not run); `test/test_config_apply`, `test/test_runner`, `test/test_contract_fixtures`, `test/support/FakeMesh.h`; `docs/library.md`.
**Size:** one session.
**Model:** claude-opus-5

## Goal

Ebeltoft has answered no console line since 29 November. Job 51688 that evening (19:33
UTC) was a `config.apply` of its regions through Risskov. It failed at *applied 0 of 1*,
and the blank line that ends a region load went out once and was lost, or was never
sent. A repeater in that mode reads every later line as a region name and answers
nothing, until a restart. Ebeltoft has been up 146 days.

Since then: 54 of 54 console lines unanswered on 9 December, 6 of 6 on 17 December, and
the same from the MeshCore app beside Risskov. Thomas: *"it does not respond to ANY cli
commands.... so even "ver" does not give anything back..."* A status request was
answered in 6 seconds, and both hops relayed the lines, so the route is not it.

`ConfigApply.h` already says the line is the one that must arrive. The code sends it
once (`retry = false`) and writes *no reply* in the job's log.

## The contract

The same words as meshmaster.dk's task 294.

A repeater in region-load mode reads every console line as a region name and answers none.
One blank line ends it, answered `OK - loaded N regions`. Outside the mode the same line is
answered like any unknown command. So the line is safe to send at any time, and its answer
says which it was.

**The closing line** is one space with no prefix. It is sent **until it is answered, three
times at most**, each try a transaction with a timestamp of its own, whatever the lease
says.

**When it is sent:**

| When | By |
|---|---|
| where a `config.apply` sends it today: at the end of a `region load`, and when such an apply fails part-way | the apply |
| before a job's first console line, after its login where it has one | a job whose claim says `closeRegionLoad` |
| after a console line went unanswered in a job where a login or a request was answered | any job, once |

**A claimed job may say `closeRegionLoad`**, beside its `credential`, `true` or absent:

```json
{"closeRegionLoad":true}
```

It is the server saying *a load may be open on this repeater*. On a job that sends no
console line it is ignored.

**A job's result says `regionLoad`**, beside its outcome, whenever the closing line was
sent, except by an apply whose load ended `OK - loaded` at the first try:

```json
{"regionLoad":{"state":"closed","tries":1,"regions":7}}
```

| `state` | When | Then |
|---|---|---|
| `closed` | a try was answered `OK - loaded N regions`; `regions` is N | a line that had gone unanswered is sent once more, whatever kind it is: it was read as a region and did not run. The job goes on |
| `none` | a try was answered with anything else: no load is open now. `tries` above 1 means an earlier try may have closed one | the job goes on |
| `unanswered` | three tries, no answer | the job sends no further console line, its restore line included, and ends `unreachable` |

`tries` is the try that was answered, or 3. `regions` is absent unless `closed`.

## Deliverables

1. **The closing line is sent until it is answered,** three times at most, in both places
   `ConfigApply.cpp` sends it. A timestamp of its own each time, no prefix, and past the
   lease as now.
2. **`closeRegionLoad` in a claim** is read into `ClaimedJob`, and the line goes out before
   the first console line of every job that sends one: one place, which every caller of
   `cliLine` passes through. The report lists the job types it covers.
3. **The check after a silence:** a console line that got no answer, in a job where a
   login or a request was answered, is followed by the closing line, once in a job.
4. **The result says `regionLoad`** as the contract has it, and the job's log says it in
   one line (the log is 1 024 bytes).
5. **After `unanswered` nothing more is sent to that console,** the restore line of
   `restoreAcl` included, and the job ends `unreachable`. After `closed` the line that
   went unanswered is sent once more.
6. **Each try is a transaction** and is counted as one. The report says what three of
   them do to a wake's budget and to the minute's.
7. **`FakeMesh` gets a repeater in load mode:** it swallows every line, answers the blank
   one with the count, and afterwards answers a blank line as the pin does outside the
   mode. The report quotes the pin's line for that answer.
8. **A fixture** of the claim's member and of each `state` of the result's member in
   `test/test_contract_fixtures`.
9. `docs/library.md`, `CHANGELOG.md` and a release note.

## Acceptance criteria

- [ ] An apply whose closing line is answered at the third try ends as one answered at the first, and its result says `closed` with `tries` 3 (the test's name).
- [ ] An apply whose closing line is never answered sends it three times and no fourth, and says `unanswered` (the test's name).
- [ ] A `cli` job with `closeRegionLoad` against a repeater in load mode: the closing line first, then the job's line, answered (the test's name).
- [ ] The same against a repeater not in the mode: `none`, and the job's line is answered (the test's name).
- [ ] The same, closing line never answered: the job's own line is not sent, no restore line is sent, the outcome is `unreachable` (the test's name).
- [ ] A `cli` job without the member, login answered, line unanswered, repeater in load mode: the closing line goes out, `closed`, and the line is sent once more and answered (the test's name).
- [ ] A job that sends no console line ignores the member (the test's name).
- [ ] No two tries of the closing line share a timestamp (the test's name).
- [ ] The report's *Not verified here* has: a repeater on a bench put into `region load` by hand and closed by a job.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Which repeaters the server marks, and reading or applying regions again after a load
  was closed: meshmaster.dk's task 294.
- `region save`, and what map a load closed half-way leaves live.
- A person loading regions by hand from the app at the same moment: the mode is the
  repeater's, not a sender's, and this line would end theirs. The report says so and
  nothing guards it.
- The access list and logins: task 97.
