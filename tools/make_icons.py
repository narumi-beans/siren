#!/usr/bin/env python3
"""Generate platform app icons from resources/icon.png.

Outputs resources/platform/{Siren.icns, siren.ico, siren.rc, siren-256.png} and
resources/platform/hicolor/siren-<size>.png, which cmake/Packaging.cmake installs
into the hicolor icon theme on Linux.
Requires Pillow. Run from anywhere: python3 tools/make_icons.py
"""
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parent.parent
src = Image.open(root / "resources/icon.png").convert("RGBA")
out = root / "resources/platform"
out.mkdir(parents=True, exist_ok=True)

src.resize((256, 256), Image.LANCZOS).save(out / "siren-256.png")
src.save(out / "siren.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
src.resize((1024, 1024), Image.LANCZOS).save(out / "Siren.icns")

HICOLOR_SIZES = (16, 24, 32, 48, 64, 128, 256, 512)
(out / "hicolor").mkdir(exist_ok=True)
for size in HICOLOR_SIZES:
    src.resize((size, size), Image.LANCZOS).save(out / "hicolor" / f"siren-{size}.png", optimize=True)

(out / "siren.rc").write_text('IDI_ICON1 ICON "siren.ico"\n')
print("wrote", *sorted(p.name for p in out.iterdir()))
