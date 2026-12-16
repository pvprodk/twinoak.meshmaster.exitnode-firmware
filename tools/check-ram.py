#!/usr/bin/env python3
"""The RAM rail: a board's static RAM does not grow unless the commit that grows it says so.

A Heltec V3 had 55 104 bytes of static RAM at the first build of this firmware (task p1-01),
172 348 in phase 1.8, 205 884 before task p1.25-78 and 222 740 after it. Nobody noticed the slope
until 16 December 2026, when Risskov - a V3 on 0.7.13 - had 38 172 bytes of *heap* free half a
minute after a power-on where `docs/observer.md` has the same board at 120 392 on 2 November, and
closed a broker slot because a call dipped under the floor the gate exists to keep. Every byte of
static RAM is a byte the heap does not have, and a board with 327 680 of them cannot afford a slope
nobody reads.

So the build says it. This reads the **linker map** of a board's build - the one file that has both
the output sections and the object every input section came from - sums the three sections the
image keeps in RAM (`.dram0.data`, `.dram0.bss`, `.noinit`, which are the sections the espressif32
platform's own ``SIZEDATAREGEXP`` sums for the ``RAM:`` line of a build), and holds the total
against the figure recorded for that board in **tools/ram-figures.json**. Over it by more than
LIMIT bytes is a failure, and the failure names the archives and the symbols that grew, largest
first, so that the next question is which one of them.

The figure is only ever changed in the commit that needs it: ``--bless`` rewrites it from the
build on disk, and a diff of that file is a reviewer's question.

    python tools/check-ram.py --env heltec_v3              the rail
    python tools/check-ram.py --env heltec_v3 --report      the archives and the 40 largest symbols
    python tools/check-ram.py --env heltec_v3 --bless       record today's figure (deliberately)
    python tools/check-ram.py --self-test                   the planted maps it must refuse

CI runs it in the build job of every board, and its self-test in the native job. Python 3 and
nothing else: no toolchain, no ELF reader, and nothing of PlatformIO.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent

FIGURES = HERE / "ram-figures.json"

# How many bytes a board's static RAM may grow by before this says no. One kilobyte: a buffer, a
# table or a string array added without a thought is more than that, and the noise of a compiler's
# own padding between one build and the next is far less.
LIMIT = 1024

# The three output sections the image keeps in internal RAM, and the three the espressif32
# platform sums for a build's `RAM:` line (its SIZEDATAREGEXP). `.dram0.data` is the initialised
# data, `.dram0.bss` the zeroed data, `.noinit` what survives a software reset.
RAM_SECTIONS = (".dram0.data", ".dram0.bss", ".noinit")

# A symbol this size and over is recorded in the figures file by name, so that a build which grew
# can be told *where*. Smaller ones are summed into the archive's total and no further: a file
# that named every one of the thousands of them would be a file nobody reads, and nothing under
# half a kilobyte moves a total by LIMIT on its own.
SYMBOL_FLOOR = 512


class RamError(Exception):
    pass


@dataclass
class Build:
    """What one linker map says about a board's static RAM."""

    sections: dict[str, int] = field(default_factory=dict)
    archives: dict[str, int] = field(default_factory=dict)
    symbols: dict[str, int] = field(default_factory=dict)  # mangled name -> bytes
    symbol_where: dict[str, str] = field(default_factory=dict)  # and the archive it came from
    fill: int = 0  # the linker's own padding between input sections, which is RAM all the same

    @property
    def total(self) -> int:
        return sum(self.sections.values())


# `.dram0.bss      0x000000003fca3418    0x1f558` - an output section, at column 0.
OUT_SECTION = re.compile(r"^(?P<name>\.[\w.]+)\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\s*$")
# The same, with the numbers on the line below because the name filled the column.
OUT_SECTION_BARE = re.compile(r"^(?P<name>\.[\w.]+)\s*$")
NUMBERS = re.compile(r"^\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\s*$")
# ` .bss._ZN2mm...E   0x000000003fca3450      0x100 .pio/build/heltec_v3/src/agent/AgentClient.cpp.o`
IN_SECTION = re.compile(
    r"^ (?P<name>\.[^\s]+)\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\s+(?P<obj>\S.*)$"
)
# The same, split over two lines because the section name filled the column.
IN_SECTION_BARE = re.compile(r"^ (?P<name>\.[^\s]+)\s*$")
IN_NUMBERS = re.compile(r"^\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)\s+(?P<obj>\S.*)$")
# ` *fill*         0x000000003fca344a        0x2`
FILL = re.compile(r"^ \*fill\*\s+0x(?P<addr>[0-9a-fA-F]+)\s+0x(?P<size>[0-9a-fA-F]+)")

# The input section prefixes a symbol's name follows: `.bss.foo`, `.data.foo`, `.noinit.foo`.
# A bare `.bss` or `.data` is a whole object's worth with no name of its own.
SECTION_PREFIX = re.compile(r"^\.(?:dram0\.)?(?:bss|data|noinit|rodata)\.?")


def archive_of(obj: str) -> str:
    """Which archive (or tree of ours) an object file belongs to, as a person would name it."""
    obj = obj.strip()
    at = obj.find(".a(")
    if at != -1:
        name = obj[:at + 2]
        return name.replace("\\", "/").rsplit("/", 1)[-1]
    norm = obj.replace("\\", "/")
    # PlatformIO compiles this project's own sources into `<build>/src/...` and a project library
    # into `<build>/lib<hash>/<library>/...`. **Our own sources are held file by file** - the
    # object path is the source path - because `src/` as one bucket says a board grew and not
    # where, and where is the whole question this rail is asked.
    m = re.search(r"/(src/.*?)\.o(bj)?$", norm)
    if m is not None:
        return m.group(1)
    m = re.search(r"/lib[0-9a-f]+/(?P<library>[^/]+)/", norm)
    if m is not None:
        return m.group("library")
    return norm.rsplit("/", 1)[-1]


def symbol_of(section: str, obj: str) -> str:
    """The symbol an input section holds, or the object's own name when the section has none."""
    rest = SECTION_PREFIX.sub("", section, count=1)
    if rest:
        return rest
    return obj.replace("\\", "/").rsplit("/", 1)[-1] + " (whole section)"


def parse_map(text: str, where: str = "the map") -> Build:
    """Read a GNU ld map and sum the three RAM sections, by archive and by symbol."""
    build = Build()
    current: str | None = None
    lines = text.splitlines()
    i = 0
    seen_any_output_section = False
    while i < len(lines):
        raw = lines[i]
        i += 1
        if raw.startswith("Cross Reference Table"):
            break
        m = OUT_SECTION.match(raw)
        if m is not None:
            current = m.group("name")
            seen_any_output_section = True
            if current in RAM_SECTIONS:
                build.sections[current] = int(m.group("size"), 16)
            continue
        m = OUT_SECTION_BARE.match(raw)
        if m is not None and i < len(lines):
            nums = NUMBERS.match(lines[i])
            if nums is not None:
                current = m.group("name")
                seen_any_output_section = True
                if current in RAM_SECTIONS:
                    build.sections[current] = int(nums.group("size"), 16)
                i += 1
                continue
        if current not in RAM_SECTIONS:
            continue
        m = FILL.match(raw)
        if m is not None:
            build.fill += int(m.group("size"), 16)
            continue
        m = IN_SECTION.match(raw)
        if m is None:
            bare = IN_SECTION_BARE.match(raw)
            if bare is not None and i < len(lines):
                nums = IN_NUMBERS.match(lines[i])
                if nums is not None:
                    i += 1
                    name, size, obj = bare.group("name"), int(nums.group("size"), 16), nums.group("obj")
                    _add(build, name, size, obj)
            continue
        _add(build, m.group("name"), int(m.group("size"), 16), m.group("obj"))
    if not seen_any_output_section:
        raise RamError(f"{where} has no output section at all: it is not a GNU ld map")
    missing = [s for s in RAM_SECTIONS if s not in build.sections]
    if missing:
        raise RamError(
            f"{where} has no {', '.join(missing)} section: this is not an ESP32 image's map, or "
            f"the linker script moved"
        )
    return build


def _add(build: Build, section: str, size: int, obj: str) -> None:
    if size == 0:
        return
    archive = archive_of(obj)
    build.archives[archive] = build.archives.get(archive, 0) + size
    symbol = symbol_of(section, obj)
    key = f"{archive}:{symbol}"
    build.symbols[key] = build.symbols.get(key, 0) + size
    build.symbol_where[key] = archive


def read_figures(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise RamError(f"{path} does not exist: run --bless to record today's figures") from None
    except json.JSONDecodeError as e:
        raise RamError(f"{path} is not JSON: {e}") from None


def recorded_symbols(build: Build) -> dict[str, int]:
    return {k: v for k, v in build.symbols.items() if v >= SYMBOL_FLOOR}


def figures_for(build: Build, note: str) -> dict:
    return {
        "measured": note,
        "total": build.total,
        "sections": {s: build.sections[s] for s in RAM_SECTIONS},
        "fill": build.fill,
        "archives": dict(sorted(build.archives.items(), key=lambda kv: (-kv[1], kv[0]))),
        "symbols": dict(sorted(recorded_symbols(build).items(), key=lambda kv: (-kv[1], kv[0]))),
    }


def check(build: Build, recorded: dict, board: str) -> list[str]:
    """The problems, one line each. An empty list is a pass."""
    problems: list[str] = []
    want = recorded.get("total")
    if not isinstance(want, int):
        return [f"{board}: tools/ram-figures.json records no total for this board"]
    grew = build.total - want
    if grew <= LIMIT:
        return problems
    problems.append(
        f"{board}: static RAM is {build.total} bytes, {grew} over the recorded {want} and over the "
        f"{LIMIT} this rail allows. Either bring it back, or record the new figure in the same "
        f"commit (python tools/check-ram.py --env {board} --bless) with the reason in the report"
    )
    before_a = recorded.get("archives", {}) or {}
    rows = [(build.archives.get(k, 0) - before_a.get(k, 0), k) for k in set(build.archives) | set(before_a)]
    rows = [r for r in rows if r[0] > 0]
    rows.sort(key=lambda r: (-r[0], r[1]))
    if rows:
        problems.append(f"{board}: the archives that grew, largest first:")
        for delta, name in rows[:12]:
            problems.append(f"    +{delta:7d}  {name}  ({before_a.get(name, 0)} -> {build.archives.get(name, 0)})")
    before_s = recorded.get("symbols", {}) or {}
    now_s = recorded_symbols(build)
    srows = [(now_s.get(k, 0) - before_s.get(k, 0), k) for k in set(now_s) | set(before_s)]
    srows = [r for r in srows if r[0] > 0]
    srows.sort(key=lambda r: (-r[0], r[1]))
    if srows:
        problems.append(f"{board}: the symbols of {SYMBOL_FLOOR} bytes and over that grew or are new, largest first:")
        for delta, name in srows[:20]:
            was = before_s.get(name, 0)
            problems.append(f"    +{delta:7d}  {name}  ({'new' if was == 0 else was} -> {now_s.get(name, 0)})")
    if not rows and not srows:
        problems.append(
            f"{board}: and no archive and no symbol of {SYMBOL_FLOOR} bytes and over grew, so the "
            f"{grew} bytes are spread over symbols smaller than that, or over the linker's padding "
            f"({recorded.get('fill', 0)} -> {build.fill})"
        )
    return problems


def report(build: Build, top: int) -> None:
    print(f"sections  {'  '.join(f'{s} {build.sections[s]}' for s in RAM_SECTIONS)}")
    attributed = sum(build.archives.values())
    print(f"total     {build.total} bytes of static RAM ({build.fill} of them the linker's padding "
          f"between input sections, and {build.total - attributed - build.fill} of them alignment "
          f"the map attributes to no object at all)")
    print(f"archives  {len(build.archives)}, largest first:")
    for name, size in sorted(build.archives.items(), key=lambda kv: (-kv[1], kv[0]))[:top]:
        print(f"  {size:8d}  {name}")
    print(f"symbols   the {top} largest:")
    for name, size in sorted(build.symbols.items(), key=lambda kv: (-kv[1], kv[0]))[:top]:
        print(f"  {size:8d}  {name}")


def map_path(build_dir: Path) -> Path:
    maps = sorted(build_dir.glob("*.map"))
    maps = [m for m in maps if m.name != "bootloader.map"]
    if not maps:
        raise RamError(f"{build_dir} holds no linker map - run pio run -e <env> first")
    return maps[0]


def run(board: str, map_file: Path, figures_path: Path, do_report: bool, top: int, bless: str | None) -> int:
    try:
        build = parse_map(map_file.read_text(encoding="utf-8", errors="replace"), str(map_file))
    except (RamError, OSError) as e:
        print(f"FAIL  {e}")
        return 1
    print(f"map       {map_file}")
    if do_report:
        report(build, top)
    if bless is not None:
        try:
            figures = read_figures(figures_path)
        except RamError:
            figures = {"note": [], "boards": {}}
        figures.setdefault("boards", {})[board] = figures_for(build, bless)
        figures["boards"] = dict(sorted(figures["boards"].items()))
        figures_path.write_text(json.dumps(figures, indent=2, sort_keys=False) + "\n", encoding="utf-8", newline="\n")
        print(f"ok    {board}: {build.total} bytes recorded in {figures_path.name} ({bless})")
        return 0
    try:
        figures = read_figures(figures_path)
    except RamError as e:
        print(f"FAIL  {e}")
        return 1
    recorded = (figures.get("boards") or {}).get(board)
    if recorded is None:
        print(f"FAIL  {figures_path.name} has no figure for {board}: every board this repository builds needs one")
        return 1
    problems = check(build, recorded, board)
    for p in problems:
        print(f"FAIL  {p}" if not p.startswith("    ") else p)
    if not problems:
        print(
            f"ok    {board}: {build.total} bytes of static RAM, against the recorded "
            f"{recorded['total']} ({build.total - recorded['total']:+d}, allowed {LIMIT}); "
            f"measured {recorded.get('measured', 'unrecorded')}"
        )
    return 1 if problems else 0


# ---- the planted cases ------------------------------------------------------------------------


def _map_text(entries: list[tuple[str, str, int, str]], sections: dict[str, int]) -> str:
    """A GNU ld map, in the shape a real one has: the three sections and their input sections.

    `entries` is (output section, input section, bytes, object), laid out exactly as ld lays them
    - the name on its own line when it is long, the numbers and the object below it.
    """
    out = ["Linker script and memory map", ""]
    for section in RAM_SECTIONS:
        out.append(f"{section}     0x000000003fc94560     0x{sections.get(section, 0):x}")
        for where, name, size, obj in entries:
            if where != section:
                continue
            if len(name) > 16:
                out.append(f" {name}")
                out.append(f"                0x000000003fc94560     0x{size:x} {obj}")
            else:
                out.append(f" {name}                0x000000003fc94560     0x{size:x} {obj}")
    out.append("")
    out.append(".flash.text     0x0000000042000020     0x100000")
    out.append(" .text          0x0000000042000020     0x100000 /x/libesp_system.a(startup.c.obj)")
    return "\n".join(out) + "\n"


def self_test() -> int:
    failures = 0

    def case(what: str, got: int, want: int, words: list[str] = [], printed: str = "") -> None:
        nonlocal failures
        ok = got == want and all(w in printed for w in words)
        failures += 0 if ok else 1
        print(f"{'ok  ' if ok else 'FAIL'}  {what}")
        if not ok:
            print(f"        exit {got}, wanted {want}")
            for w in words:
                if w not in printed:
                    print(f"        did not say: {w!r}")

    import contextlib
    import io

    def run_with(entries, sections, figures, board="heltec_v3", bless=None, do_report=False):
        with tempfile.TemporaryDirectory() as d:
            m = Path(d) / "firmware.map"
            m.write_text(_map_text(entries, sections), encoding="utf-8")
            f = Path(d) / "ram-figures.json"
            if figures is not None:
                f.write_text(json.dumps(figures) + "\n", encoding="utf-8")
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                code = run(board, m, f, do_report, 40, bless)
            written = json.loads(f.read_text(encoding="utf-8")) if f.exists() else {}
            return code, buf.getvalue(), written

    # A build of our own sources and one archive, and the figure that records it.
    base_entries = [
        (".dram0.bss", ".bss._ZN2mm6bufferE", 4096, ".pio/build/heltec_v3/src/main.cpp.o"),
        (".dram0.bss", ".bss.wifi_rxbufs", 20480, "/x/esp32s3/libnet80211.a(ieee80211_api.o)"),
        (".dram0.data", ".data._ZN2mm5rootsE", 2048, ".pio/build/heltec_v3/src/agent/AgentClient.cpp.o"),
        (".noinit", ".noinit._ZN2mm4keptE", 256, ".pio/build/heltec_v3/src/Health.cpp.o"),
    ]
    base_sections = {".dram0.bss": 24576, ".dram0.data": 2048, ".noinit": 256}
    code, out, blessed = run_with(base_entries, base_sections, None, bless="the self-test")
    case("a build blesses its own figures", code, 0, ["26880 bytes recorded"], out)

    code, out, _ = run_with(base_entries, base_sections, blessed)
    case("and the same build then passes the rail", code, 0, ["26880 bytes of static RAM"], out)

    # A 2 000-byte array planted in one of our own files: over the limit, and named.
    planted = base_entries + [
        (".dram0.bss", ".bss._ZN2mm12_GLOBAL__N_117thePlantedScratchE", 2000,
         ".pio/build/heltec_v3/src/observer/Observer.cpp.o"),
    ]
    code, out, _ = run_with(planted, {**base_sections, ".dram0.bss": 24576 + 2000}, blessed)
    case(
        "a planted 2 000-byte array is refused, and named",
        code, 1,
        ["2000 over the recorded 26880", "_ZN2mm12_GLOBAL__N_117thePlantedScratchE",
         "src/observer/Observer.cpp", "the symbols"],
        out,
    )

    # The same 2 000 bytes in an archive of upstream's: held all the same - every byte of static
    # RAM is a byte the heap does not have, whoever wrote it.
    planted_up = base_entries + [
        (".dram0.bss", ".bss.mesh_tables", 2000, "/x/libMeshCore.a(target.cpp.o)"),
    ]
    code, out, _ = run_with(planted_up, {**base_sections, ".dram0.bss": 24576 + 2000}, blessed)
    case("and so is one in an archive of upstream's", code, 1, ["libMeshCore.a", "mesh_tables"], out)

    # A kilobyte is the slack: 1 024 over passes, 1 025 does not.
    for grew, want in ((1024, 0), (1025, 1)):
        code, out, _ = run_with(
            base_entries + [(".dram0.bss", ".bss.small", grew, ".pio/build/heltec_v3/src/main.cpp.o")],
            {**base_sections, ".dram0.bss": 24576 + grew},
            blessed,
        )
        case(f"{grew} bytes over is {'allowed' if want == 0 else 'refused'}", code, want, [], out)

    # A build that *shrank* passes, and says by how much: task 93's own case.
    code, out, _ = run_with(
        base_entries[:1] + base_entries[2:], {**base_sections, ".dram0.bss": 4096}, blessed
    )
    case("a build that shrank passes and says so", code, 0, ["-20480"], out)

    # A board with no figure of its own, and a figures file that is not there at all.
    code, out, _ = run_with(base_entries, base_sections, blessed, board="heltec_v9")
    case("a board with no recorded figure is refused", code, 1, ["has no figure for heltec_v9"], out)
    code, out, _ = run_with(base_entries, base_sections, None)
    case("and so is a missing figures file", code, 1, ["does not exist"], out)

    # A map that is not an image's map, and one with no RAM section.
    with tempfile.TemporaryDirectory() as d:
        m = Path(d) / "firmware.map"
        m.write_text("nothing of the kind\n", encoding="utf-8")
        f = Path(d) / "ram-figures.json"
        f.write_text(json.dumps(blessed) + "\n", encoding="utf-8")
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            code = run("heltec_v3", m, f, False, 40, None)
        case("a map with no output section at all is refused", code, 1, ["not a GNU ld map"], buf.getvalue())
    with tempfile.TemporaryDirectory() as d:
        m = Path(d) / "firmware.map"
        m.write_text("Linker script and memory map\n\n.flash.text     0x42000020     0x10\n", encoding="utf-8")
        f = Path(d) / "ram-figures.json"
        f.write_text(json.dumps(blessed) + "\n", encoding="utf-8")
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            code = run("heltec_v3", m, f, False, 40, None)
        case("a map with no .dram0.bss is refused", code, 1, ["is not an ESP32 image's map"], buf.getvalue())

    # The parser's own arithmetic: the archives and the symbols add up to the sections, padding
    # apart. A rail whose parts do not sum is a rail that is reading something else.
    build = parse_map(_map_text(base_entries, base_sections))
    ok = sum(build.archives.values()) + build.fill == build.total == 26880
    failures += 0 if ok else 1
    print(f"{'ok  ' if ok else 'FAIL'}  the archives and the padding add up to the three sections")
    ok = (build.archives.get("src/main.cpp") == 4096
          and build.archives.get("src/agent/AgentClient.cpp") == 2048
          and build.archives.get("src/Health.cpp") == 256
          and build.archives.get("libnet80211.a") == 20480)
    failures += 0 if ok else 1
    print(f"{'ok  ' if ok else 'FAIL'}  each of our own sources is its own bucket and an archive is its own")

    print(f"{failures} failed")
    return 1 if failures else 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--env", help="the PlatformIO environment whose .pio/build/<env> to read")
    src.add_argument("--map", type=Path, help="a linker map to read directly (with --board)")
    src.add_argument("--self-test", action="store_true", help="run the script's own planted cases")
    ap.add_argument("--board", help="the board the --map belongs to; defaults to --env")
    ap.add_argument("--figures", type=Path, default=FIGURES, help="the figures file to hold the build against")
    ap.add_argument("--report", action="store_true", help="print the archives and the largest symbols")
    ap.add_argument("--top", type=int, default=40, help="how many archives and symbols --report prints")
    ap.add_argument("--bless", nargs="?", const="", metavar="WHY",
                    help="record this build's figures as the board's, with a note of where they come from")
    args = ap.parse_args(argv)
    if args.self_test:
        return self_test()
    board = args.board or args.env
    if board is None:
        print("FAIL  --map needs --board: a figure is per board")
        return 1
    if args.map is not None:
        m = args.map
    else:
        try:
            m = map_path(ROOT / ".pio" / "build" / args.env)
        except RamError as e:
            print(f"FAIL  {e}")
            return 1
    return run(board, m, args.figures, args.report, args.top, args.bless)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
