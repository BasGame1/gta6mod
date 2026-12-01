import hashlib, json, zipfile

ZERO = "0" * 64
with zipfile.ZipFile("unsigned.zip", "r") as z:
    files = {i.filename: z.read(i.filename) for i in z.infolist() if not i.is_dir()}

sigs = [
    {"name": k.replace("\\", "/"), "size": len(v), "hash": hashlib.sha256(v).hexdigest()}
    for k, v in sorted(files.items()) if k != "mod.json"
]
manifest = json.loads(files["mod.json"])
manifest["signatures"] = sigs + [{"name": "mod.json", "size": 0, "hash": ZERO}]

for _ in range(4):
    draft = json.dumps(manifest, indent=2).encode("utf-8")
    manifest["signatures"][-1]["size"] = len(draft)

h = hashlib.sha256(draft).hexdigest()
files["mod.json"] = draft.replace(ZERO.encode(), h.encode(), 1)

with zipfile.ZipFile("signed.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for k, v in files.items():
        z.writestr(k, v)
