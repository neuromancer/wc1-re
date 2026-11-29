#!/usr/bin/env python3
"""Copy dosbox3d's Wing Commander multiplayer definitions into this tree.

The SDL2 port plays in the same rooms as dosbox3d's WC1 multiplayer, so it
takes its protocol and its room client from there rather than keeping copies
of its own:

    python3 bin/sync-wcnet.py /path/to/dosbox3d [--ref origin/retrovega]

- src/port/net/wc1.proto: the messages and fields of dosbox3d's src/wc.proto
  that WC1 uses, with their names and numbers;
- third_party/wclobby/: the C ABI over lobbylink's Rust client;
- third_party/lobbylink/: that client, at the commit dosbox3d pins;
- tests/net/wc1_vectors.h: libprotobuf's encoding (protoc's, against the
  full wc.proto, and against it with its repeated numbers packed) of each
  message in tests/net/wc1_samples.txt.

The files are read from the git objects at the given ref, so a dirty
checkout does not matter. With --check nothing is written and the exit
status says whether this tree differs. Run `make net-proto` afterwards to
regenerate the nanopb sources.
"""
import argparse
import io
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROTO_OUT = ROOT / "src/port/net/wc1.proto"
WCLOBBY_OUT = ROOT / "third_party/wclobby"
LOBBYLINK_OUT = ROOT / "third_party/lobbylink"
SAMPLES = ROOT / "tests/net/wc1_samples.txt"
VECTORS_OUT = ROOT / "tests/net/wc1_vectors.h"

# The messages WC1 sends, and the enums they use.
KEEP_TYPES = [
    "FixedVector", "Vector", "Location", "Damage", "WeaponFire", "ShipHealth",
    "Spawn", "Despawn", "ShipUpdate", "GameState", "AutoPilotState",
    "AutoPilotEvent", "Event", "MissionEnd", "PlayerEnd", "Frame", "Connect",
    "Game", "ClientStartMissionReq", "ClientStartBriefingReq", "Chat",
    "ServerSendBriefingStart", "NetworkMessage",
]

# Fields of those messages that only Wing Commander II, RetroVega or other
# games set. Fields whose type is left out go too.
DROP_FIELDS = {
    "ShipUpdate": {"cloak"},
    "MissionEnd": {"campaign_state"},
    "PlayerEnd": {"landed_on_plus_one"},
    "Frame": {"manned_turret"},
    "Game": {"start_view"},
    "ServerSendBriefingStart": {
        "campaign_state", "mission_ship_table", "nav_point_table",
        "player_mission_ship",
    },
    "NetworkMessage": {"restart_choice"},
}

SCALARS = {
    "double", "float", "int32", "int64", "uint32", "uint64", "sint32",
    "sint64", "fixed32", "fixed64", "sfixed32", "sfixed64", "bool", "string",
    "bytes",
}

WCLOBBY_FILES = ["Cargo.toml", "Cargo.lock", "README.md", "include/", "src/"]
LOBBYLINK_FILES = ["clients/rust/Cargo.toml", "clients/rust/src/"]
FIELD_RE = re.compile(r"^\s*(optional|required|repeated)\s+([\w.]+)\s+(\w+)\s*=")


def git(repo, *args):
    return subprocess.run(["git", "-C", str(repo), *args], check=True,
                          capture_output=True).stdout


def archive(repo, ref, paths):
    """The files under paths at ref, as {relative path: bytes}."""
    data = git(repo, "archive", "--format=tar", ref, *paths)
    files = {}
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        for member in tar.getmembers():
            if member.isfile():
                files[member.name] = tar.extractfile(member).read()
    return files


def top_level_blocks(text):
    """Split a proto file into (name, text) blocks; name is None between them."""
    blocks = []
    lines = text.splitlines(keepends=True)
    i = 0
    pending = []
    while i < len(lines):
        line = lines[i]
        m = re.match(r"^(message|enum)\s+(\w+)\s*\{", line)
        if not m:
            pending.append(line)
            i += 1
            continue
        # Comment lines right above a block belong to it.
        lead = []
        while pending and pending[-1].lstrip().startswith("//"):
            lead.insert(0, pending.pop())
        if pending:
            blocks.append((None, "".join(pending)))
        pending = []
        depth = 0
        body = []
        while True:
            body.append(lines[i])
            depth += lines[i].count("{") - lines[i].count("}")
            i += 1
            if depth == 0:
                break
        blocks.append((m.group(2), "".join(lead + body)))
    if pending:
        blocks.append((None, "".join(pending)))
    return blocks


def filter_block(name, text, keep):
    """Drop the fields of a message that WC1 does not use."""
    drop = DROP_FIELDS.get(name, set())
    lines = text.splitlines(keepends=True)
    out = []
    comments = []
    for line in lines:
        if line.lstrip().startswith("//"):
            comments.append(line)
            continue
        m = FIELD_RE.match(line)
        if m:
            ftype, fname = m.group(2), m.group(3)
            if fname in drop or (ftype not in SCALARS and ftype not in keep):
                comments = []
                continue
        out.extend(comments)
        comments = []
        out.append(line)
    out.extend(comments)
    return "".join(out)


def wc1_proto(source, origin):
    keep = set(KEEP_TYPES)
    blocks = {name: text for name, text in top_level_blocks(source) if name}
    missing = [name for name in KEEP_TYPES if name not in blocks]
    if missing:
        sys.exit("sync-wcnet: wc.proto has no " + ", ".join(missing))
    parts = [
        "// The Wing Commander 1 part of dosbox3d's src/wc.proto, " + origin + ".\n"
        "// Generated by bin/sync-wcnet.py: change it there, not here. The package\n"
        "// names the C types and changes nothing on the wire.\n\n"
        'syntax = "proto2";\n\npackage wcnet;\n',
    ]
    for name in KEEP_TYPES:
        parts.append("\n" + filter_block(name, blocks[name], keep).rstrip("\n") + "\n")
    return "".join(parts)


def samples():
    """The messages of wc1_samples.txt, as (name, foreign, text)."""
    found = []
    for line in SAMPLES.read_text().splitlines():
        if line.startswith("## "):
            words = line[3:].split()
            found.append([words[0], "foreign" in words[1:], ""])
        elif found and line and not line.startswith("#"):
            found[-1][2] += line + "\n"
    return found


def packed(source):
    """wc.proto with every repeated number packed, as nanopb always sends them."""
    def pack(m):
        line = m.group(0)
        return line if "packed" in line else line.replace(";", " [packed=true];", 1)
    numbers = "|".join(sorted(SCALARS - {"string", "bytes"}))
    return re.sub(r"^\s*repeated\s+(?:" + numbers + r")\s+\w+\s*=\s*\d+[^;]*;",
                  pack, source, flags=re.M)


def vectors(source, origin):
    """wc1_vectors.h: each sample as libprotobuf encodes it, from the proto as
    it is (what DOSBox sends) and with its numbers packed (what nanopb sends)."""
    protoc = shutil.which("protoc")
    if protoc is None:
        sys.exit("sync-wcnet: protoc is needed to encode tests/net/wc1_samples.txt")
    out = [
        "/* libprotobuf's encoding of each message in wc1_samples.txt, by the\n"
        f"   src/wc.proto of {origin}: as it is, and with every repeated number\n"
        "   packed. Generated by bin/sync-wcnet.py. */\n\n",
    ]
    table = []

    def array(name, data):
        rows = [", ".join(f"0x{b:02x}" for b in data[i:i + 12])
                for i in range(0, len(data), 12)]
        return (f"static const unsigned char {name}[] = {{\n    "
                + ",\n    ".join(rows) + "\n};\n")

    with tempfile.TemporaryDirectory() as tmp:
        Path(tmp, "wc.proto").write_text(source)
        Path(tmp, "packed.proto").write_text(packed(source))
        for name, foreign, text in samples():
            encoded = []
            for proto in ("wc.proto", "packed.proto"):
                run = subprocess.run([protoc, "-I", tmp, "--encode=NetworkMessage", proto],
                                     input=text.encode(), capture_output=True)
                if run.returncode != 0:
                    sys.exit(f"sync-wcnet: protoc cannot encode sample {name}:\n"
                             + run.stderr.decode())
                encoded.append(run.stdout)
            out.append(array(f"kSent_{name}", encoded[0]))
            out.append(array(f"kPacked_{name}", encoded[1]))
            table.append(f'    {{ "{name}", {int(foreign)}, kSent_{name}, sizeof(kSent_{name}),\n'
                         f"      kPacked_{name}, sizeof(kPacked_{name}) }},\n")
    out.append("\nstatic const struct {\n    const char *name;\n    int foreign;\n"
               "    const unsigned char *data;\n    size_t size;\n"
               "    const unsigned char *packed;\n    size_t packedSize;\n} kVectors[] = {\n"
               + "".join(table) + "};\n")
    return "".join(out)


def readme(name, what, origin, files, licence):
    return (
        f"{name}, {what}, is copied from {origin} by bin/sync-wcnet.py.\n\n"
        "The files are unmodified: " + ", ".join(files) + ".\n"
        "Run the script again to update them rather than editing them here.\n\n"
        f"{licence}\n"
    )


def tree(files, prefix, out_dir, extra):
    """The wanted contents of out_dir, as {path: bytes}."""
    wanted = {}
    for path, data in files.items():
        wanted[out_dir / path[len(prefix):]] = data
    for path, data in extra.items():
        wanted[out_dir / path] = data
    return wanted


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("dosbox3d", type=Path, help="a dosbox3d checkout")
    parser.add_argument("--ref", default="origin/retrovega",
                        help="the dosbox3d commit to copy (default %(default)s)")
    parser.add_argument("--check", action="store_true",
                        help="report differences and write nothing")
    args = parser.parse_args()

    repo = args.dosbox3d
    commit = git(repo, "rev-parse", "--verify", args.ref + "^{commit}").decode().strip()
    origin = f"dosbox3d {commit[:10]}"
    tree_line = git(repo, "ls-tree", commit, "lobbylink").decode().split()
    if len(tree_line) < 3 or tree_line[1] != "commit":
        sys.exit("sync-wcnet: that dosbox3d commit pins no lobbylink submodule")
    lobby_commit = tree_line[2]
    lobby_repo = repo / "lobbylink"
    try:
        git(lobby_repo, "cat-file", "-e", lobby_commit + "^{commit}")
    except subprocess.CalledProcessError:
        sys.exit(f"sync-wcnet: {lobby_repo} lacks lobbylink {lobby_commit[:10]}; "
                 "run `git submodule update --init lobbylink` there")

    source = git(repo, "show", f"{commit}:src/wc.proto").decode()
    wanted = {
        PROTO_OUT: wc1_proto(source, origin).encode(),
        VECTORS_OUT: vectors(source, origin).encode(),
    }

    wclobby = archive(repo, commit, ["wclobby/" + f for f in WCLOBBY_FILES])
    wanted.update(tree(wclobby, "wclobby/", WCLOBBY_OUT, {
        "README.wc1": readme("wclobby", "the C ABI over lobbylink's Rust client",
                             origin + " (its wclobby/ directory)", WCLOBBY_FILES,
                             "wclobby is under the GNU General Public License, version 2 or later,\n"
                             "as dosbox3d is (Cargo.toml).").encode(),
    }))
    lobby = archive(lobby_repo, lobby_commit, LOBBYLINK_FILES + ["LICENSE"])
    license_text = lobby.pop("LICENSE")
    wanted.update(tree(lobby, "", LOBBYLINK_OUT, {
        "LICENSE": license_text,
        "README.wc1": readme("lobbylink's Rust client",
                             "the room client that wclobby uses",
                             f"lobbylink {lobby_commit[:10]}, the commit {origin} pins",
                             LOBBYLINK_FILES + ["LICENSE"],
                             "lobbylink is under the licence in LICENSE.").encode(),
    }))

    stale = []
    for out_dir in (WCLOBBY_OUT, LOBBYLINK_OUT):
        if out_dir.exists():
            stale += [p for p in out_dir.rglob("*") if p.is_file() and p not in wanted]
    changed = [p for p, data in sorted(wanted.items())
               if not p.exists() or p.read_bytes() != data]

    for path in changed:
        print(("differs: " if args.check else "updated: ") + str(path.relative_to(ROOT)))
    for path in stale:
        print(("extra:   " if args.check else "removed: ") + str(path.relative_to(ROOT)))
    if args.check:
        return 1 if changed or stale else 0
    for path in changed:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(wanted[path])
    for path in stale:
        path.unlink()
    if not changed and not stale:
        print(f"Up to date with {origin}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
