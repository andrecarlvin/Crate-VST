#!/bin/bash
# Adds Demucs, the free neural stem splitter, for Crate Seven. Needs about 3 GB of space.
set -e
echo "Setting up studio stems for Crate Seven. This takes a few minutes."
PY=""
for v in python3.12 python3.11 python3.10 python3.13 python3; do
  if command -v $v >/dev/null && $v -c 'import sys; sys.exit(not ((3,9) <= sys.version_info[:2] <= (3,13)))'; then PY=$v; break; fi
done
if [ -z "$PY" ]; then echo; echo "Python 3.9 to 3.13 is needed. Install 3.12 from https://www.python.org/downloads/ and run this again."; read -r -p "Press Return to close."; exit 1; fi
mkdir -p "$HOME/.crate-seven"
$PY -m venv "$HOME/.crate-seven/demucs-env"
"$HOME/.crate-seven/demucs-env/bin/pip" install --upgrade pip
"$HOME/.crate-seven/demucs-env/bin/pip" install demucs "torch<2.9" "torchaudio<2.9" soundfile
"$HOME/.crate-seven/demucs-env/bin/demucs" --help >/dev/null
echo; echo "Done. Load a record in Crate Seven. The first one takes longer, because the model downloads once."
read -r -p "Press Return to close."
