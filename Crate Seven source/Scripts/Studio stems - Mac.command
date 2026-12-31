#!/bin/bash
# Adds Demucs, the free neural stem splitter, for Crate Seven. Needs about 3 GB of space.
set -e
echo "Setting up studio stems for Crate Seven. This takes a few minutes."
PY=""
for v in python3.12 python3.11 python3.10 python3.13 python3; do
  # PyTorch for Intel Macs stops at Python 3.12.
  MAX=13; if [ "$(uname -m)" = "x86_64" ]; then MAX=12; fi
  if command -v $v >/dev/null && $v -c "import sys; sys.exit(not ((3,9) <= sys.version_info[:2] <= (3,$MAX)))"; then PY=$v; break; fi
done
if [ -z "$PY" ]; then echo; echo "Python 3.9 to 3.12 is needed. Install 3.12 from https://www.python.org/downloads/ and run this again."; [ -t 0 ] && read -r -p "Press Return to close."; exit 1; fi
ENV="$HOME/.crate-seven/demucs-env"
mkdir -p "$HOME/.crate-seven"
$PY -m venv "$ENV"
"$ENV/bin/pip" install --upgrade pip
# The last PyTorch for Intel Macs (2.2) needs NumPy 1.
NUMPY="numpy"; if [ "$(uname -m)" = "x86_64" ]; then NUMPY="numpy<2"; fi
"$ENV/bin/pip" install demucs "torch<2.9" "torchaudio<2.9" soundfile "$NUMPY"
echo "Downloading the splitting models..."
"$ENV/bin/python" -c "from demucs.pretrained import get_model; get_model('htdemucs'); get_model('htdemucs_ft')"
"$ENV/bin/demucs" --help >/dev/null
# Optional extras: without them everything still works, only slower. OpenVINO is for Intel processors.
echo "Adding the fast splitter..."
if [ "$(uname -m)" = "x86_64" ]; then "$ENV/bin/pip" install --no-deps "openvino<2026" || echo "OpenVINO isn't available here. Carrying on without it."; fi
"$ENV/bin/python" "$(dirname "$0")/fast_stems.py" || echo "The fast splitter didn't download. Run this again to retry."
echo; echo "Done. Load a record in Crate Seven and studio stems are made automatically."
if [ -t 0 ]; then read -r -p "Press Return to close."; fi
