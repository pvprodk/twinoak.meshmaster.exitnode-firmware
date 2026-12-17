# 98 — The way home a flood proved

**Depends on:** —
**Spec:** `src/mesh/AgentMesh.cpp` (the comment ~L314–335 and `tellTheWayBack` ~L336; `onPeerPathRecv` after `onPeerDataRecv` ~L662, which keeps the payload's path and returns false; `routeOf`); `lib/agent-core/include/agent/IMesh.h` (`ReplyRoute` ~L70, `MeshReply` ~L92, `WayBack`); `lib/agent-core/src/JobRunner.cpp` (`tellTheWayBack` ~L203, `noteReplyRoute` ~L241, the discover's run, `runRouteFlood` ~L1547, and task 97's table of ways back told); `lib/agent-core/src/JobResults.cpp` (`writeDiscoverResult` ~L185) and `JobEnvelopes.cpp` (the claim's `path` ~L440); MeshCore at the pin, `.pio/libdeps/heltec_v3/MeshCore/src/Mesh.cpp` (direct routing ~L88–105, the reciprocal path return ~L150–180, `routeRecvPacket` ~L344) and `examples/simple_repeater/MyMesh.cpp` (`onPeerPathRecv` ~L900, which stores what it is told as the client's out path); `test/test_runner`, `test/test_contract_fixtures`, `test/support/FakeMesh.h`; `docs/library.md` §8.
**Size:** one session.
**Model:** claude-opus-5

## Goal

Passed on to Thomas, 17 December: *"Asymmetriske led: efter et flood-login fortæller du
vejen tilbage som forespørgslens sti vendt om. MeshCores egen klient gør noget andet. I
Mesh.cpp sender den en PATH med pkt->path, altså de hop repeaterens flood-svar faktisk kom
hjem igennem. Den vej er bevist i svarets retning, og den skal ikke vendes."*

It is so. Stock `Mesh.cpp` answers a flooded path return with `createPathReturn(…,
pkt->path, pkt->path_len, …)`: the hops the reply came home by. This firmware's
`onPeerPathRecv` returns false on purpose, so that every send passes the airtime gate and
is logged, keeps only the payload's path, and `tellTheWayBack()` sends that reversed. The
reply's own path is thrown away. So the way out is proven by the flood, and the way home is
assumed to be the same hops backwards.

After this task the reply's own path is kept, told, and reported.

## The contract

The same words as meshmaster.dk's task 297.

The reply to a flooded request carries two paths. Its payload names the hops the request
went **out** by. The packet itself arrives with the hops it came **home** by, in the order
travelled, which is the order a repeater sends along: it is not to be reversed.

**A `discover` and a `route.flood` say both** where the reply came flooded:

```json
{"path":{"hops":["6933","89B8"],"home":["89B8","6933"]}}
```

`home` is the packet's own path as it arrived, at the width it arrived in, and an empty
list when it was heard with no hop between. Absent when the reply did not come flooded.

**For the rest of that job the way back told is `home`,** when its hashes are two bytes or
wider (D-33). Narrower, it is `hops` reversed as before, and the log says so.

**A claim may say `path.home`** beside `path.hops`, in the same shape. When it does, the
way back told is `home`. When it does not, `hops` reversed, as now.

## Deliverables

1. **The path return's own path is kept** beside the one in its payload, with its width
   and with *no hops* told apart from *not known*.
2. **`tellTheWayBack()` tells it** where the contract says so, still from the job runner,
   past the airtime gate and logged. `onPeerPathRecv` goes on returning false.
3. **`path.home` in a claim** is read into `ClaimedJob` and told in place of `hops`
   reversed.
4. **`discover` and `route.flood` report `home`.**
5. **Task 97's table holds the way back that was told,** so a claim whose `home` changes
   is told again and one whose `home` is the same is not.
6. **The report says, read at the pin, who chooses the width of a flooded reply's
   hashes:** the request it answers, or the repeater's own `path.hash.mode`. And what a
   repeater with 1-byte hashes therefore gives.
7. **`FakeMesh` gets a repeater whose flooded reply comes home by other hops** than the
   request went out by.
8. **Fixtures** of the result's and the claim's `path`. `docs/library.md` §8,
   `CHANGELOG.md` and a release note.

## Acceptance criteria

- [ ] A flooded login whose reply came home by other hops: the way back told is the reply's own path, in the order it arrived (the test's name).
- [ ] The same with 1-byte hashes on the reply: the way out reversed is told and the log says why (the test's name).
- [ ] A flooded reply heard with no hop between: the way back told has no hops (the test's name).
- [ ] A claim with `path.home`: that is told. A claim without: `hops` reversed, packet for packet as before this task (the tests' names).
- [ ] A `discover` and a `route.flood` report `home` when the reply came flooded and not otherwise (the tests' names).
- [ ] Nothing is sent from inside `onPeerPathRecv` (the test's name).
- [ ] The report has deliverable 6's answer with its lines.
- [ ] The report's *Not verified here* has: a flood on the air to a repeater two hops away, and the reply after it seen coming home by the path told.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- Which claims the server puts `path.home` in: it puts it in none yet (meshmaster.dk's
  task 297 keeps and shows it).
- What a trace goes home by.
- What the result and the log say about paths: task 99.
