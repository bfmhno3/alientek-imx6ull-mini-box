#!/usr/bin/env python3
"""Tell the editor how the U-Boot sources of this repository are compiled.

U-Boot builds copies of them under <variant>/build/src, so take the commands
that Kbuild recorded there and point them back at the originals.
"""

import json
import shlex
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
repo = here.parent.parent
bsp = repo / "bsp/u-boot/files"
# GCC options that clang rejects.
GCC_ONLY = {"-mthumb-interwork", "-mword-relocations"}


def commands(build):
    """Map a path in the U-Boot tree to the arguments that compile it."""
    found = {}
    # The SPL objects come last: they only fill in what U-Boot proper lacks.
    for record in sorted(
        build.glob("out/**/.*.o.cmd"),
        key=lambda p: (p.relative_to(build / "out").parts[0] == "spl", p),
    ):
        lines = record.read_text().splitlines()
        source = next((l for l in lines if l.startswith("source_")), None)
        if source is None:
            continue
        source = source.split(" := ", 1)[1]
        if not source.startswith(f"{build}/src/") or not source.endswith(".c"):
            continue
        command = lines[0].split(" := ", 1)[1].replace("$$", "$").replace("\\#", "#")
        arguments = shlex.split(command)
        # Kbuild may append another command after the compiler's, such as objtool.
        arguments = arguments[: arguments.index(source) + 1]
        arguments = [
            a for a in arguments if not a.startswith("-Wp,") and a not in GCC_ONLY
        ]
        found.setdefault(source.removeprefix(f"{build}/src/"), arguments)
    return found


# A later lab configures more of U-Boot, so its build wins.
builds = sorted(here.glob("[0-9]*/*/build"), reverse=True)
known = {}
for build in builds:
    for path, arguments in commands(build).items():
        known.setdefault(path, (build, arguments))

entries = []
for root in [bsp, *sorted(here.glob("[0-9]*/*/u-boot"))]:
    for file in sorted(root.rglob("*.c")):
        path = str(file.relative_to(root))
        if path not in known:
            print(f"skipped, not in any build: {file.relative_to(repo)}")
            continue
        build, arguments = known[path]
        entries.append(
            {
                "directory": str(build / "out"),
                "file": str(file),
                "arguments": [*arguments[:-1], str(file)],
            }
        )

# Board headers include their neighbours in the U-Boot tree with quotes. Compile
# them like the board's C file, searching the directory they are copied to.
board = known.get("board/alientek/imx6ull-mini/imx6ull-mini.c")
for header in sorted((bsp / "include/configs").glob("*.h")) if board else []:
    build, arguments = board
    entries.append(
        {
            "directory": str(build / "out"),
            "file": str(header),
            "arguments": [
                *arguments[: arguments.index("-c")],
                "-iquote",
                str(build / "src/include/configs"),
                "-xc-header",
                str(header),
            ],
        }
    )

if not entries:
    sys.exit("error: no U-Boot build yet, run: just u-boot build 08-driver-model solution")
output = repo / "compile_commands.json"
if output.exists():
    # Keep what the other stages put there.
    entries += [
        e
        for e in json.loads(output.read_text())
        if not any(Path(e["file"]).is_relative_to(d) for d in (here, bsp))
    ]
output.write_text(json.dumps(entries, indent=2) + "\n")
print(f"{output.relative_to(repo)}: {len(entries)} files")
