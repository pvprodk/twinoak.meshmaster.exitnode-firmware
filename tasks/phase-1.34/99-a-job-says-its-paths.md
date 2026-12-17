# 99 — A job says its paths

**Depends on:** 98
**Spec:** `lib/agent-core/src/JobRunner.cpp` (the way back's log line in `tellTheWayBack` ~L203–232, `noteReplyRoute` ~L241, the callers of `describeSend` ~L429, ~L624, ~L686, ~L898, ~L1500); `src/mesh/AgentMesh.cpp` (`logFrame` ~L81, `logRxRaw` ~L115, `logRx` ~L128, `onRecvPacket` ~L147: where every received frame passes; the sends ~L452, ~L554, ~L573, ~L736); `lib/agent-core/src/JobEnvelopes.cpp` (the result ~L486–540: `pathUsed`, `hops`, the log's last `kMaxJobLogChars`); the job's log (`JobLog`, 1 024 bytes); `lib/agent-core/include/agent/IMesh.h` (`MeshReply` ~L92); MeshCore at the pin (`Packet::calculatePacketHash`: over the payload, so a relayed copy has the hash of the packet sent); `tools/check-ram.py` and `tools/ram-figures.json`; `test/test_runner`, `test/test_job_results`, `test/test_contract_fixtures`; `docs/library.md`.
**Size:** one session.
**Model:** claude-opus-5

## Goal

Thomas, 17 December: *"Could we get the inbound and outbound paths on a job?"* and *"i'd
like to log it on the job! So its easier to see in the logs"*.

Job 83257 that day was a `telemetry` from Kibæk through DK_6933_Kibæk to TwinOak Nr
Snede. Three attempts, twelve packets with the ways back, seven of them asking, one
answer. Its log says *no reply (direct)* six times and not one hop by name. To learn that
the hop had relayed them (ten of the twelve were heard), and that the replies which did
come were sent along the way back told, took MeshView's packets of seven hours read by
hand. The exit node had heard all of it with its own radio.

Job 83256 before it shows the other half: its log had lost its beginning.

## The contract

The same words as meshmaster.dk's task 297.

**A job that told a way back says which,** beside `pathUsed`:

```json
{"pathHome":["6933"],"pathHomeFrom":"reversed"}
```

| `pathHomeFrom` | The way back told was |
|---|---|
| `reversed` | the way out, backwards |
| `flood` | the own path of a flooded reply of this job |
| `claim` | the claim's `path.home` |

The last one told, where a job told more than one.

**A job that sent through a hop says what it heard:**

```json
{"air":{"sent":9,"relayHeard":8,"asked":5,"answered":1}}
```

| Member | Counts |
|---|---|
| `sent` | packets sent direct through one hop or more, way backs included |
| `relayHeard` | those this exit node then heard its first hop send on: the same packet by its hash, within the wait for its answer, or within 5 seconds for a way back |
| `asked` | those of `sent` that expect an answer |
| `answered` | the answers that came |

It is evidence and nothing else: nothing waits, is sent again or fails because a relay was
or was not heard. Absent from a job that sent nothing through a hop.

## Deliverables

1. **The result says `pathHome` and `pathHomeFrom`.**
2. **The relay is listened for:** the hash of a packet sent direct through a hop is kept,
   and a received frame with that hash inside the window counts. Two sends at most are
   held, a way back and the send after it. Nothing else reads it.
3. **The result says `air`.**
4. **The log names the hops,** in one line an exchange as now:
   - the way back by its hops: `way back 89B8/6933 (flood), 1435 ms to clear`;
   - a send with what was heard: `login (acl) try 1: no reply (direct via 6933, relayed)`
     or `(direct via 6933, relay not heard)`;
   - a flooded reply by the hops it came through: `reply flooded via 89B8/6933`.
   The wording is this task's to settle. The hops are the point.
5. **The job's log holds 2 048 bytes,** so that these words do not cost a job its start.
   The report gives a V3's RAM before and after, and `tools/ram-figures.json` follows. If
   the RAM rail or the result's buffer cannot take it, the log stays at 1 024 and the
   report says so.
6. **Fixtures** of the three members. `docs/library.md`, `CHANGELOG.md` and a release
   note.

## Acceptance criteria

- [ ] A job that told the way out reversed says `reversed`, one that told a flooded reply's path says `flood`, one that told the claim's says `claim` (the tests' names).
- [ ] Seven packets through a hop, six relays heard, one answer: `air` says so (the test's name).
- [ ] A relay heard after the window is not counted, and a frame with another hash never is (the tests' names).
- [ ] A job with no hop has no `air` (the test's name).
- [ ] A job whose relay is never heard runs, retries and ends exactly as before this task (the test's name).
- [ ] The log of a job through two hops names both, in a way back and in a send (the test's name).
- [ ] The report has deliverable 5's figures.
- [ ] The report's *Not verified here* has: a job on a board through one hop, and its `air` beside what MeshView shows for the same minutes.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- The hash of every packet in the result, for the server to look up who else heard it.
- The SNR of a relay or of a reply.
- Acting on a relay that was not heard.
