"""Turns the pictures from make_art.js into the files the build uses. Needs Pillow."""
from pathlib import Path
from PIL import Image

here = Path(__file__).parent
out = here / "out"

icon = Image.open(out / "icon.png").convert("RGBA")
icon.resize((256, 256), Image.LANCZOS).save(here / "Julienne.ico", sizes=[(s, s) for s in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
icon.resize((232, 232), Image.LANCZOS).save(here / "wizard-small.png")
Image.open(out / "wizard.png").convert("RGB").save(here / "wizard.png")
