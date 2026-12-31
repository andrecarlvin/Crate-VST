import hashlib, io, os, sys, tarfile, urllib.request
# Fetches Spleeter's 4-stem model (146 MB) from its maker, for the fast split.
to = os.path.join(os.path.expanduser("~"), ".crate-seven", "spleeter")
names = ["model.data-00000-of-00001", "model.index"]  # the index last: the plugin looks for it
if all(os.path.exists(os.path.join(to, n)) for n in names):
    sys.exit()
data = urllib.request.urlopen("https://github.com/deezer/spleeter/releases/download/v1.4.0/4stems.tar.gz", timeout=60).read()
if hashlib.sha256(data).hexdigest() != "3adb4a50ad4eb18c7c4d65fcf4cf2367a07d48408a5eb7d03cd20067429dfaa8":
    sys.exit("The download was damaged.")
os.makedirs(to, exist_ok=True)
with tarfile.open(fileobj=io.BytesIO(data)) as t:
    for n in names:
        with open(os.path.join(to, n), "wb") as f:
            f.write(t.extractfile(n).read())
