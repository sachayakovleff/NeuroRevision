"""Fail closed unless every intended artifact and hash is present."""
import argparse
import hashlib
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("version")
parser.add_argument("directory", type=Path)
args = parser.parse_args()
base = f"NeuroRevision-{args.version}"
names = [base + suffix for suffix in (
    "-windows-x64.zip", "-windows-x64-Setup.exe",
    "-macos-arm64.dmg", "-macos-x86_64.dmg",
)]
expected = set(names) | {name+".sha256" for name in names}
found = {path.name for path in args.directory.iterdir() if path.is_file()}
if found != expected:
    raise SystemExit(f"Unexpected or missing release files: {found ^ expected}")
for name in names:
    path = args.directory / name
    with path.open("rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    checksum = (args.directory / (name+".sha256")).read_text(encoding="ascii").strip().split()
    if checksum != [digest, name] or not path.stat().st_size:
        raise SystemExit(f"Hash or size mismatch: {name}")
    print(f"Verified {name}")
