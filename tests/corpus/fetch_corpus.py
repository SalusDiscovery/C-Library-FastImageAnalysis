#!/usr/bin/env python3
"""
Reproducible LFA Stress-Test Corpus Manager (zero third-party Python dependencies).

Usage:
  python3 tests/corpus/fetch_corpus.py --list       # Show manifest & local dataset status
  python3 tests/corpus/fetch_corpus.py --fetch      # Download auto_fetch public subsets into test_data/public/
  python3 tests/corpus/fetch_corpus.py --inspect    # Summarize image counts & formats in test_data/
"""

import argparse
import json
import os
import re
import struct
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = Path(__file__).resolve().parent / "manifest.json"
IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".bmp", ".tif", ".tiff", ".ppm"}


def load_manifest():
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        return json.load(f)


def probe_image_dimensions(path: Path):
    """Lightweight header-only PNG/JPEG/PPM dimension reader (zero external deps)."""
    try:
        with open(path, "rb") as f:
            head = f.read(32)
            # PNG
            if head[:8] == b"\x89PNG\r\n\x1a\n" and len(head) >= 24:
                w, h = struct.unpack(">II", head[16:24])
                bit_depth = head[24] if len(head) > 24 else 8
                return w, h, f"PNG ({bit_depth}-bit)"
            # PPM (P6)
            if head[:2] == b"P6":
                f.seek(0)
                tokens = []
                while len(tokens) < 4:
                    line = f.readline().decode("ascii", errors="ignore").strip()
                    if not line or line.startswith("#"):
                        continue
                    tokens.extend(line.split())
                return int(tokens[1]), int(tokens[2]), f"PPM (max={tokens[3]})"
            # JPEG
            if head[:2] == b"\xff\xd8":
                f.seek(2)
                while True:
                    b = f.read(1)
                    if not b:
                        break
                    while b != b"\xff":
                        b = f.read(1)
                        if not b:
                            return None
                    marker = f.read(1)
                    while marker == b"\xff":
                        marker = f.read(1)
                    if not marker:
                        break
                    m = marker[0]
                    if m in (0xC0, 0xC1, 0xC2, 0xC3):
                        seg = f.read(7)
                        if len(seg) == 7:
                            precision = seg[2]
                            h, w = struct.unpack(">HH", seg[3:7])
                            return w, h, f"JPEG ({precision}-bit)"
                        break
                    elif m in (0xD8, 0xD9, 0x01):
                        continue
                    else:
                        length_bytes = f.read(2)
                        if len(length_bytes) < 2:
                            break
                        seg_len = struct.unpack(">H", length_bytes)[0]
                        f.seek(max(0, seg_len - 2), os.SEEK_CUR)
    except Exception:
        return None
    return None


def cmd_list(manifest):
    storage = REPO_ROOT / manifest["storage_dir"]
    print(f"Corpus Storage Root: {storage} (gitignored)\n")
    for ds in manifest["tiers"]["tier1_public"]["datasets"]:
        ds_dir = storage / "public" / ds["id"]
        count = sum(1 for p in ds_dir.rglob("*") if p.is_file() and p.suffix.lower() in IMAGE_EXTS) if ds_dir.exists() else 0
        auto = "auto-fetch" if ds.get("auto_fetch") else "manual"
        print(f"  [{ds['id']}] ({auto}) — {ds['name']}")
        print(f"    URL     : {ds['source_url']}")
        print(f"    License : {ds['license']}")
        print(f"    Tags    : {', '.join(ds.get('diversity_tags', []))}")
        print(f"    Local   : {count} image(s) in {ds_dir.relative_to(REPO_ROOT)}")
        if not ds.get("auto_fetch") and count == 0:
            print(f"    Note    : {ds.get('manual_instructions', '')}")
        print()

    lab_dir = REPO_ROOT / manifest["tiers"]["tier4_lab_dinolite"]["local_dir"]
    lab_count = sum(1 for p in lab_dir.rglob("*") if p.is_file() and p.suffix.lower() in IMAGE_EXTS) if lab_dir.exists() else 0
    print(f"  [tier4_lab_dinolite] — {lab_count} image(s) in {lab_dir.relative_to(REPO_ROOT)}")


def sanitize_filename(title: str) -> str:
    name = title.replace("File:", "").strip()
    name = re.sub(r"[^A-Za-z0-9._-]+", "_", name)
    return re.sub(r"_+", "_", name).strip("_")


def fetch_wikimedia_dataset(ds, out_dir: Path, max_files: int):
    files = ds.get("files", [])[:max_files]
    if not files:
        return
    thumb_width = int(ds.get("thumb_width", 1200))
    headers = {
        "User-Agent": "FastImageAnalysis-CorpusFetcher/1.0 (https://github.com/jaywarrick/C-Library-FastImageAnalysis)"
    }
    meta_by_title = {f["title"]: f for f in files}
    titles_param = "|".join(f["title"] for f in files)
    api_url = "https://commons.wikimedia.org/w/api.php?" + urllib.parse.urlencode({
        "action": "query",
        "titles": titles_param,
        "prop": "imageinfo",
        "iiprop": "url|size|mime|extmetadata",
        "iiurlwidth": thumb_width,
        "format": "json"
    })
    print(f"Fetching [{ds['id']}] ({len(files)} Wikimedia Commons files, target width <= {thumb_width}px) ...")
    try:
        req = urllib.request.Request(api_url, headers=headers)
        with urllib.request.urlopen(req, timeout=25) as resp:
            payload = json.loads(resp.read().decode("utf-8"))
    except urllib.error.URLError as e:
        print(f"  [WARN] Wikimedia API query failed: {e}")
        return

    pages = payload.get("query", {}).get("pages", {})
    attributions = []
    downloaded = 0
    for page in pages.values():
        title = page.get("title", "")
        ii_list = page.get("imageinfo") or []
        if not ii_list:
            print(f"  [WARN] Missing imageinfo for {title}")
            continue
        ii = ii_list[0]
        dl_url = ii.get("thumburl") or ii.get("url")
        if not dl_url:
            continue
        spec = meta_by_title.get(title, {})
        fname = spec.get("filename") or sanitize_filename(title)
        # Preserve extension matching downloaded URL when Wikimedia renders thumbs as .jpg
        if dl_url.lower().endswith(".jpg") and not fname.lower().endswith(".jpg"):
            fname = Path(fname).stem + ".jpg"
        dest = out_dir / fname
        extm = ii.get("extmetadata", {})
        author_raw = extm.get("Artist", {}).get("value", "")
        author_clean = re.sub(r"<[^>]+>", "", author_raw).strip()
        lic = extm.get("LicenseShortName", {}).get("value", "Unknown")
        attributions.append({
            "filename": fname,
            "title": title,
            "category": spec.get("category", "real_world"),
            "notes": spec.get("notes", ""),
            "license": lic,
            "author": author_clean[:160],
            "source_url": ii.get("descriptionurl") or f"https://commons.wikimedia.org/wiki/{urllib.parse.quote(title)}",
            "orig_width": ii.get("width"),
            "orig_height": ii.get("height")
        })
        if dest.exists() and dest.stat().st_size > 1024:
            downloaded += 1
            continue
        try:
            req = urllib.request.Request(dl_url, headers=headers)
            with urllib.request.urlopen(req, timeout=25) as r, open(dest, "wb") as f:
                f.write(r.read())
            downloaded += 1
            print(f"  + {dest.relative_to(REPO_ROOT)}")
        except Exception as e:
            print(f"  [WARN] Failed to download {title}: {e}")

    attr_path = out_dir / "attribution.json"
    with open(attr_path, "w", encoding="utf-8") as f:
        json.dump(sorted(attributions, key=lambda x: x["filename"]), f, indent=2)
    print(f"  Done ({downloaded} image(s) present; attribution saved to {attr_path.relative_to(REPO_ROOT)}).\n")


def cmd_fetch(manifest, max_files=20):
    storage = REPO_ROOT / manifest["storage_dir"] / "public"
    storage.mkdir(parents=True, exist_ok=True)
    (REPO_ROOT / manifest["tiers"]["tier4_lab_dinolite"]["local_dir"]).mkdir(parents=True, exist_ok=True)

    for ds in manifest["tiers"]["tier1_public"]["datasets"]:
        if not ds.get("auto_fetch"):
            continue
        out_dir = storage / ds["id"]
        out_dir.mkdir(parents=True, exist_ok=True)
        if ds.get("fetch_type") == "wikimedia_files":
            fetch_wikimedia_dataset(ds, out_dir, max_files=max_files)
            continue
        if not ds.get("api_url"):
            continue
        print(f"Fetching [{ds['id']}] from {ds['api_url']} ...")
        try:
            req = urllib.request.Request(ds["api_url"], headers={"User-Agent": "FastImageAnalysis-CorpusFetcher"})
            with urllib.request.urlopen(req, timeout=15) as resp:
                entries = json.loads(resp.read().decode("utf-8"))
        except urllib.error.URLError as e:
            print(f"  [WARN] Network fetch skipped/failed for {ds['id']}: {e}")
            continue

        downloaded = 0
        for item in entries:
            if downloaded >= max_files:
                break
            name = item.get("name", "")
            dl_url = item.get("download_url")
            if not dl_url or Path(name).suffix.lower() not in IMAGE_EXTS:
                continue
            dest = out_dir / name
            if dest.exists():
                downloaded += 1
                continue
            try:
                urllib.request.urlretrieve(dl_url, dest)
                downloaded += 1
                print(f"  + {dest.relative_to(REPO_ROOT)}")
            except Exception as e:
                print(f"  [WARN] Failed to download {name}: {e}")
        print(f"  Done ({downloaded} image(s) present).\n")


def cmd_inspect(manifest):
    storage = REPO_ROOT / manifest["storage_dir"]
    if not storage.exists():
        print("No local test_data/ directory found yet. Run with --fetch or add lab images.")
        return
    imgs = sorted(p for p in storage.rglob("*") if p.is_file() and p.suffix.lower() in IMAGE_EXTS)
    print(f"Found {len(imgs)} image(s) under {storage.relative_to(REPO_ROOT)}:")
    for p in imgs:
        info = probe_image_dimensions(p)
        meta = f"{info[0]}x{info[1]} {info[2]}" if info else "unknown format"
        print(f"  - {p.relative_to(REPO_ROOT)}  [{meta}, {p.stat().st_size / 1024:.1f} KB]")


def main():
    parser = argparse.ArgumentParser(description="Manage the 4-Tier LFA Stress-Test Corpus.")
    parser.add_argument("--list", action="store_true", help="List manifest datasets and local counts.")
    parser.add_argument("--fetch", action="store_true", help="Fetch auto_fetch public datasets.")
    parser.add_argument("--inspect", action="store_true", help="Inspect dimensions/formats of local images.")
    parser.add_argument("--max-files", type=int, default=20, help="Max images per auto-fetched dataset.")
    args = parser.parse_args()

    manifest = load_manifest()
    if args.fetch:
        cmd_fetch(manifest, max_files=args.max_files)
    if args.inspect:
        cmd_inspect(manifest)
    if args.list or not (args.fetch or args.inspect):
        cmd_list(manifest)


if __name__ == "__main__":
    main()
