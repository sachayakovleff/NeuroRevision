"""Set release version in this CI checkout only (never commit it back)."""
import argparse
import re
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("version")
args = parser.parse_args()
if not re.fullmatch(r"13\.0\.[1-9][0-9]{0,8}", args.version):
    raise SystemExit("Invalid CI version")
path = Path(__file__).resolve().parents[1] / "CMakeLists.txt"
text = path.read_text(encoding="utf-8")
text, count = re.subn(r"(?m)^(project\(NeuroRevision VERSION )\d+\.\d+\.\d+(?= LANGUAGES)", lambda m: m[1]+args.version, text)
if count != 1:
    raise SystemExit("CMake version not found")
path.write_text(text, encoding="utf-8")
