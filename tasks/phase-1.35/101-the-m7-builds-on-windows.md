# 101 — The M7 builds on Windows

**Depends on:** —
**Spec:** `platformio.ini`, `[env:thinknode_m7]` (~L536–548: `-D RADIO_CLASS=CrcCheckedLR1110`, `-include ${PROJECT_DIR}/src/mesh/CrcCheckedLR1110.h`, `-D WRAPPER_CLASS=CrcCheckedLR1110Wrapper`); `src/mesh/CrcCheckedLR1110.h` (its guard, and why it is forced in: `variants/thinknode_m7/target.cpp` is MeshCore's and includes nothing of ours); `src/mesh/MeshCoreHeaders.h`; `tasks/phase-1.31/reports/91.md` (*Deviations*, the error as this machine printed it); `tasks/RUNBOOK.md` §2; `.github/workflows/ci.yml` (`build (thinknode_m7)`).
**Size:** one session, short.
**Model:** claude-opus-5

## Goal

Since pull request 114 the M7's build fails on this machine and passes in CI. Task
p1.31-91's report:

```
cc1plus.exe: fatal error: UsersThomasDocumentsGitHubtwinoak.meshmaster.exitnode-firmware/src/mesh/CrcCheckedLR1110.h: No such file or directory
```

The backslashes of `${PROJECT_DIR}` are eaten before the compiler sees the path. CI
builds on Linux, so releases are whole, but every session here has had to build the M7
in the container, and a build that only one of two machines can make is a build nobody
checks twice.

## Deliverables

1. **The header reaches the compiler on Windows and on Linux alike.** How is this task's
   to choose (a path that needs no expanding, one that is quoted for both shells, or the
   class brought in another way) and the report says why that one.
2. **`pio run -e thinknode_m7` is green on this machine,** in PowerShell, outside the
   container. The report has the line.
3. **The image is the image:** the M7's static RAM and its sections' sizes, before and
   after, built the same way. They are equal, or the report says what moved and why.
4. **Nothing of a Heltec's environment changes.**

## Acceptance criteria

- [ ] The M7 builds on this machine outside the container, and the report shows it.
- [ ] CI's `build (thinknode_m7)` is green.
- [ ] The report has deliverable 3's figures.
- [ ] `git diff` of `platformio.ini` touches `[env:thinknode_m7]` alone.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- What the class does to the radio.
- Building anything else outside the container.
