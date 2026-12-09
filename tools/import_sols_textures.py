#!/usr/bin/env python3
"""Download the public texture preview images from selected SOLS/Prineside TXD pages.

This imports the actual image files served by the catalogue (not SOLS server-only
DFF/TXD packs). Every file keeps its source URL and TXD name in source_manifest.json.
"""
from __future__ import annotations
import hashlib, json, os, re, sys, time
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import urljoin, urlparse, unquote
import requests
from PIL import Image

BASE = "https://solsroleplay.com"
OUT = Path("app/src/main/assets/textures/sols")
TXDS = [
    # Station facade, interior furniture, landscaping and surrounding plaza.
    "capitol_lawn", "cj_tables",
    "airport1_sfse", "airport2", "airport3_las", "airportgnd_sfse",
    "airportpillar", "airportdetail", "airportrminl_sfse",
    "airportwelcome_sfse", "baggage", "bistro_plants", "ab_veg",
    "beach_las", "beach_las2", "airoads_las", "break_road",
    "break_street1", "break_street2", "all_walls",
]
MAX_PER_TXD = 40
MAX_BYTES = 16 * 1024 * 1024
SESSION = requests.Session()
SESSION.headers.update({"User-Agent": "Maersel-erp-asset-import/1.0 (SOLS catalogue attribution included)"})

class ImageRefs(HTMLParser):
    def __init__(self):
        super().__init__()
        self.refs = set()
    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        for key in ("src", "data-src", "data-original", "href"):
            value = a.get(key, "")
            if value:
                self._add(value)
        for key in ("srcset", "data-srcset"):
            value = a.get(key, "")
            for part in value.split(","):
                if part.strip():
                    self._add(part.strip().split()[0])
        style = a.get("style", "")
        for value in re.findall(r"url\((.*?)\)", style):
            self._add(value.strip().strip("'\""))
    def _add(self, value):
        value = value.strip()
        if value.startswith(("data:", "javascript:", "#")):
            return
        absolute = urljoin(BASE, value)
        parsed = urlparse(absolute)
        if parsed.scheme not in ("http", "https"):
            return
        if parsed.netloc not in ("solsroleplay.com", "www.solsroleplay.com"):
            return
        path = parsed.path.lower()
        # Keep only actual GTA SA texture-catalogue image files.
        # Exclude SOLS site logos/icons and model-preview thumbnails.
        if path.startswith("/dev/files/gtasa_samp_game_texture/png/") and any(
            path.endswith(ext) for ext in (".webp", ".png", ".jpg", ".jpeg")
        ):
            self.refs.add(absolute)

def main():
    OUT.mkdir(parents=True, exist_ok=True)
    # Remove files from earlier broad scraping runs; only curated texture files remain.
    for existing in OUT.iterdir():
        if existing.is_file() and existing.name != "source_manifest.json":
            existing.unlink()
    records, failures = [], []
    for txd in TXDS:
        page = f"{BASE}/dev/gtasa_samp_game_texture/view/{txd}/"
        try:
            response = SESSION.get(page, timeout=30)
            response.raise_for_status()
            parser = ImageRefs()
            parser.feed(response.text)
            refs = sorted(parser.refs)
            if not refs:
                failures.append({"txd": txd, "reason": "No image URLs found in TXD page"})
                print(f"[skip] {txd}: no image URLs discovered")
                continue
            saved = 0
            for index, url in enumerate(refs[:MAX_PER_TXD], 1):
                try:
                    image = SESSION.get(url, timeout=30)
                    image.raise_for_status()
                    if len(image.content) > MAX_BYTES or not image.content:
                        continue
                    digest = hashlib.sha256(image.content).hexdigest()
                    # Convert SOLS WebP to PNG for the native Android C++ decoder.
                    rgba = Image.open(io.BytesIO(image.content)).convert("RGBA")
                    encoded = io.BytesIO()
                    rgba.save(encoded, format="PNG", optimize=True)
                    png_bytes = encoded.getvalue()
                    name = f"{txd}_{index:02d}_{digest[:10]}.png"
                    target = OUT / name
                    target.write_bytes(png_bytes)
                    records.append({
                        "file": name, "txd": txd, "source_url": url,
                        "source_page": page, "sha256": digest,
                        "bytes": len(png_bytes), "source_bytes": len(image.content),
                        "format": "image/png", "source_format": image.headers.get("Content-Type", "")
                    })
                    saved += 1
                except Exception as exc:
                    failures.append({"txd": txd, "url": url, "reason": str(exc)})
            print(f"[ok] {txd}: downloaded {saved} image(s)")
            time.sleep(0.25)
        except Exception as exc:
            failures.append({"txd": txd, "reason": str(exc)})
            print(f"[error] {txd}: {exc}")
    manifest = {
        "source": "SOLS Roleplay / Prineside DevTools",
        "source_url": "https://solsroleplay.com/dev/gtasa_samp_game_texture/",
        "attribution": "Texture catalogue and images by Prineside DevTools / therainycat. SOLS hosts the catalogue with permission. Credit the source when reusing.",
        "scope": "Station spawn building, interior, furniture, forecourt and greenery; no railway assets.",
        "note": "Downloaded files are catalogue-served texture images, not reconstructed TXD archives. They still need matching UV/material assignments. SOLS custom DFF/TXD server packs are not downloaded by this script.",
        "downloaded_count": len(records),
        "files": records,
        "failures": failures,
    }
    (OUT / "source_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"Finished: {len(records)} image(s), {len(failures)} issue(s)")
    if not records:
        sys.exit("No texture images downloaded; refusing to report a successful import.")

if __name__ == "__main__":
    main()
