# 90 — The private key over USB

**Depends on:** 88 (its list is what keeps the key off the server, and this task adds the test)
**Spec:** `src/main.cpp` (`identity_store` ~L186; the identity loaded or made ~L472–491; `status`' identity line ~L597); MeshCore at the pin, read where the build has it: `src/helpers/CommonCLI.cpp` (`get prv.key`, `set prv.key`), `src/Identity.h` (`LocalIdentity`, `readFrom`, `writeTo`, the key's size) and `src/helpers/IdentityStore.*`; `src/console/Console.h` (~L3–9: what is echoed as asterisks and what a reply never holds), `Console.cpp` (`secretValueIsBeingTyped` ~L33) and `Parser.h` (`kMaxLineLen` 200); `src/settings/Keys.h` (`KeyClass` ~L82–87) and `Keys.cpp` (`findKey`, how `wifi.pwd` is another name); `lib/agent-core/include/agent/Credentials.h` (the rails a secret has here); `test/test_credentials`, `test/test_console_parser`; `docs/console.md`; `README.md` (*Provisioning it*); meshmaster.dk's `docs/ops/exit-nodes.md` (~L200–230: what the server does when an exit node's companion key changes; read-only).
**Size:** one session.
**Model:** claude-opus-5

## Goal

Thomas, 16 December, for the owner of exit node 11: *"He also requested that he could
retrive the privatekey via USB? I know you can do this on native meshcore and it is very
nice to have when upgrading hardware. Can we make a task for that aswell? get/set prvkey"*

An exit node's key is what its repeaters hold in their access lists and what meshmaster.dk
knows it by. A board that dies or is replaced takes the key with it today, and every
association has to be made again. MeshCore's own firmware prints the private key on its
serial console and takes one there. This board gets the same two commands, **on the cable
and nowhere else**.

## Deliverables

1. **`get prv.key`** prints the private key as MeshCore's console prints it at the pin: the
   same bytes, as the same hex, of the same length. A key read from a MeshCore node can
   then be set here and the other way round. The report quotes MeshCore's lines, with
   file and line at the pin, and a test builds a `LocalIdentity` from the printed text and
   compares its public key.
2. **`set prv.key <hex>`**, echoed as asterisks while it is typed, like a secret's value.
   Refused in one `error:` line that names what is wrong: not hex, the wrong length,
   whatever MeshCore's own `set prv.key` refuses at the pin and for its reason, or no
   identity store to keep it in. A key that is taken is stored as `_main` through
   `identity_store`, read back and compared.
3. **A store that fails leaves the old identity as it was.** The task finds what the file
   system allows (the old file written back, or a second name and a rename) and a test
   with a store that fails halfway holds it. The answer then says the key was not stored.
4. **It is used from the next restart, and the board says so.** The answer is `ok: identity
   <the first 12 hex of its public key>, reboot to use it`. Until then the mesh, the
   observer's sign-in and the heartbeat run on the old one, and `status`' identity line
   says a new one is stored.
5. **It is not a setting.** Not a row of the key table: `get` without a key, the settings
   report, an ask from the server and `erase confirm` neither print it, take it nor forget
   it. `help` names the two commands. A test for each.
6. **Nowhere but the reply on the port.** Not the log or the ring, not the display, not the
   heartbeat, not an answer to the server: `get prv.key` asked for through task 88 gets
   its refusal line, and a test holds that. The buffer the hex passes through is wiped
   when the reply is written or the key stored. A rail in `test/test_credentials`' manner
   reads the files the key's bytes pass through for the names of the log, the ring and the
   uplink.
7. **Both spellings.** `prv.key` as MeshCore has it and `prvkey` as Thomas wrote it, the way
   `wifi.pwd` is `wifi.pass`.
8. **The line fits.** `set prv.key ` and the key's hex inside the console's 200 characters
   (a test with the longest such line).
9. **Docs.** `docs/console.md`: the two commands, and *Moving an exit node to a new board*:
   `get prv.key` on the old one; on the new one `set prv.key`, `set meshmaster.token` (a
   token cannot be read off a board, so a new one is issued on the exit node's page), and
   `reboot`; **the old board switched off first**, because two boards with one key on the
   air answer for each other; and what meshmaster.dk does when an exit node reports a key
   it has not seen on it. And one plain paragraph on the risk: whoever holds the board and
   a cable can read the key, as they can already read the settings and the file system of
   a board without flash encryption. `README.md`, `CHANGELOG.md`, and a line for
   `docs/field.md`'s sheet.

## Acceptance criteria

- [ ] The printed key rebuilds the board's identity, and a key printed by MeshCore's own code at the pin is taken (the tests' names).
- [ ] Each refusal of deliverable 2 is one `error:` line and stores nothing (tests).
- [ ] A failed store leaves `_main` byte for byte what it was (the test's name).
- [ ] After a `set`, the heartbeat's public key is the old one until a restart and the new one after it (test, behind the seam).
- [ ] `get`, the settings report, an ask from the server, `erase confirm` and task 88's path each leave the key alone (the tests' names).
- [ ] The typed key is echoed as asterisks and is in no log line (test), and the rail fails on a planted log call.
- [ ] `pio test -e native` green, every board builds, the frame rail, the RAM rail (`tools/check-ram.py`) and the library's host rail (`tools/check-library-host.py`) green, CI green.

## Out of scope

- The key from or to the server, in any form.
- Flash encryption.
- Forgetting an identity (`erase confirm` leaves it, as before).
- Anything in meshmaster.dk: a board that comes back with the key it had is the exit node it was.
