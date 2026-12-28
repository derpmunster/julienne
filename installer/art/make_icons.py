"""Turns the pictures from make_art.js into the files the build uses. Needs Pillow."""
from pathlib import Path
from PIL import Image

here = Path(__file__).parent
out = here / "out"

for name, prefix in (("Julienne", ""), ("Tahdistin", "tahdistin-")):
    icon = Image.open(out / f"{prefix}icon.png").convert("RGBA")
    icon.resize((256, 256), Image.LANCZOS).save(here / f"{name}.ico", sizes=[(s, s) for s in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
    icon.resize((232, 232), Image.LANCZOS).save(here / f"{prefix}wizard-small.png")
    Image.open(out / f"{prefix}wizard.png").convert("RGB").save(here / f"{prefix}wizard.png")
