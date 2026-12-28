#!/usr/bin/env python3
r"""Pack JA2 animation STIs into per-file wide sprite sheets.

JA2 stores a whole animation sequence inside ONE .sti file: the STI header's
nsub field counts sub-images (frames), each with its own (ox, oy) placement
offset on the file's canvas (e.g. Anims files: up to 192 frames in one 640x480
STI). Converting one PNG per sub-image produces millions of files.

This tool packs each animation file into ONE wide sheet instead: frames are
laid out left-to-right (file order = animation order), each frame keeps its
placement offset inside its cell. Single-frame files get a plain PNG.

Output layout (mirrors the input tree under --outdir, like sti2png.py):
  <outdir>\<rel-path>.png        the wide sheet for the file
  <outdir>\_index\index-*.json   batched frame indices (per --meta files)

The frame index tells consumers how to slice the sheet back into frames:
  { "src": "<relative sti path>", "subCount": N, "canvas": [w, h],
    "frames": [ {i, x, y, w, h}, ... ] }   // x,y = top-left within the sheet

Decoding machinery is shared with sti2png.py (proven ETRLE/RGB565 decoder,
round-trip verified by that tool).

Usage:
  python sti2sheets.py <input-dir> <output-dir> [--workers N] [--limit N]
                       [--no-resume] [--sample N] [--meta N]
"""
import argparse
import json
import sys
import time
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from sti2png import decode_sti_bytes  # shared decoder

GAP = 2  # empty pixels between frame cells


def pack_sheet(subs, canvas_w, canvas_h):
    """Pack sub-frames into one wide sheet, preserving placement offsets.

    Frame content includes whatever the original 640x480-style canvas would
    clip: a frame at offset (-12,-29) only shows its (max(0,ox)..w) part in
    the original composition, so the packed cell must reproduce exactly that
    visible (cropped) rectangle. Consumers slice with the returned x/y/w/h.

    Inputs:  subs     - list of (offset_x, offset_y, RGBA image), animation
                        order
             canvas_w - original canvas width (clip bound)
             canvas_h - original canvas height (clip bound)
    Outputs: (sheet RGBA image, frames index list) or (None, None) if empty
    """
    if not subs:
        return None, None

    # Per frame: the visible rect within the frame image after canvas clipping.
    cells = []
    for ox, oy, img in subs:
        x0, y0 = max(0, ox), max(0, oy)
        x1, y1 = min(canvas_w, ox + img.width), min(canvas_h, oy + img.height)
        if x1 <= x0 or y1 <= y0:
            cells.append(None)  # fully clipped away
            continue
        cells.append((x0, y0, x1, y1, img.crop((x0, y0, x1, y1))))

    sheet_w = sum(c[4].width if c else 1 for c in cells) + GAP * (len(cells) - 1)
    sheet_h = max((c[4].height if c else 1) for c in cells)

    from PIL import Image
    sheet = Image.new('RGBA', (sheet_w, sheet_h), (0, 0, 0, 0))
    frames = []
    x = 0
    for i, c in enumerate(cells):
        if c is None:
            frames.append(dict(i=i, x=x, y=0, w=0, h=0))
        else:
            x0, y0, _, _, cropped = c
            sheet.alpha_composite(cropped, (x, 0))
            frames.append(dict(i=i, x=x, y=0, w=cropped.width, h=cropped.height))
        x += (c[4].width if c else 1) + GAP
    return sheet, frames


def convert_one(job):
    """Worker: pack one STI file (all its sub-images) into a single sheet.

    Inputs:  job - (src path, dst path under output root, src root)
    Outputs: (src, success bool, message, meta dict or None)
    """
    src, dst, src_root = job
    try:
        data = Path(src).read_bytes()
        canvas, subs, hdr = decode_sti_bytes(data)

        d = Path(dst)
        d.parent.mkdir(parents=True, exist_ok=True)

        if len(subs) == 1 and subs[0][0] == 0 and subs[0][1] == 0:
            # plain single-frame image: no packing needed, no index required
            subs[0][2].save(d.with_name(d.stem + '.png'))
            return (str(src), True, '1 png', None)

        sheet, frames = pack_sheet(subs, canvas.width, canvas.height)
        sheet.save(d.with_name(d.stem + '.png'))
        meta = dict(src=str(Path(src).relative_to(src_root)).replace('\\', '/'),
                    subCount=len(subs),
                    canvas=[canvas.width, canvas.height],
                    frames=frames)
        return (str(src), True, f'{len(subs)} frames', meta)
    except Exception as e:
        return (str(src), False, f'{type(e).__name__}: {e}', None)


def collect_files(indir):
    root = Path(indir)
    seen = set()
    out = []
    for f in root.rglob('*.sti'):
        key = str(f).lower()
        if key not in seen:
            seen.add(key)
            out.append(f)
    return sorted(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('input_dir')
    ap.add_argument('output_dir')
    ap.add_argument('--workers', type=int, default=8)
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--sample', type=int, default=0,
                    help='randomly sample N files (testing)')
    ap.add_argument('--no-resume', action='store_true',
                    help='re-pack sheets that already exist')
    ap.add_argument('--meta', type=int, default=500,
                    help='files per meta index file (0 = single big index)')
    args = ap.parse_args()

    files = collect_files(args.input_dir)
    root = Path(args.input_dir)
    if args.sample:
        import random
        random.seed(0)
        files = random.sample(files, min(args.sample, len(files)))
    if not args.no_resume:
        # resume by exact mirrored output path (names can collide across dirs)
        before = len(files)
        files = [f for f in files
                 if not (Path(args.output_dir) / f.relative_to(root)).with_suffix('.png').exists()]
        print(f'resume: {before - len(files)} already packed, {len(files)} to go')
    if args.limit:
        files = files[:args.limit]
    if not files:
        print('nothing to do')
        return 0

    print(f'packing {len(files)} files with {args.workers} workers')
    root = Path(args.input_dir)
    outroot = Path(args.output_dir)

    ok = fail = 0
    meta_batch = []
    batch_no = 0
    t0 = time.time()

    def flush_metas():
        nonlocal batch_no
        if not meta_batch:
            return
        batch_dir = outroot / '_index'
        batch_dir.mkdir(parents=True, exist_ok=True)
        batch_no += 1
        idx_file = batch_dir / f'index-{batch_no:04d}.json'
        idx_file.write_text(json.dumps(meta_batch))
        meta_batch.clear()

    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        futs = [pool.submit(convert_one, (f, outroot / f.relative_to(root), root))
                for f in files]
        for i, fu in enumerate(as_completed(futs), 1):
            src, good_, msg, meta = fu.result()
            ok += good_
            fail += not good_
            if not good_:
                print(f'FAIL {src}: {msg}', file=sys.stderr)
            elif meta is not None:
                meta_batch.append(meta)
                if args.meta and len(meta_batch) >= args.meta:
                    flush_metas()
            if i % 500 == 0 or i == len(futs):
                print(f'  {i}/{len(futs)} ({time.time()-t0:.0f}s) ok={ok} fail={fail}')
    flush_metas()

    sheets = len(list(outroot.rglob('*.png')))
    print(f'done: {ok} ok, {fail} failed in {time.time()-t0:.0f}s; sheet pngs in output: {sheets}')
    return 1 if fail and not ok else 0


if __name__ == '__main__':
    sys.exit(main())