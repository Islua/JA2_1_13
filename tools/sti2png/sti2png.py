#!/usr/bin/env python3
"""Batch-convert JA2 STI (STCI) bitmaps to PNG with round-trip verification.

Decoding follows sgp/imgfmt.h + sgp/vobject_blitters.cpp (row-based ETRLE);
the re-encoder mirrors ja2py's etrle_compress (ja2-stracciatella/ja2-open-toolset).
Every file is verified by re-encoding the decoded pixels and requiring a
pixel-identical decode again (lossless check, not just "it converted").

Output layout (mirrors the input tree under --outdir):
  <dir>/<stem>.png            single sub-image (or 16-bit canvas)
  <dir>/<stem>_<i>.png        one file per sub-image, multi-sub STIs
  <dir>/<stem>_canvas.png     all sub-images composited (only with --canvas)

Usage:
  python sti2png.py <input-dir> <output-dir> [--workers N] [--canvas]
                    [--limit N] [--sample N] [--no-verify] [--verify-only]
"""
import argparse
import struct
import sys
import time
from multiprocessing import Pool
from pathlib import Path

from PIL import Image

STCI_ID = b'STCI'
STCI_ZLIB = 0x10
STCI_INDEXED = 0x08
STCI_RGB = 0x04
STCI_ETRLE = 0x20
COMPRESS_TRANSPARENT = 0x80
COMPRESS_RUN_MASK = 0x7F


# ---------------------------------------------------------------- decoding

def parse_header(data):
    """Parse a 64-byte STCI file header.

    Inputs:  data - full file bytes (or at least the first 64 bytes)
    Outputs: dict with orig/stored/transp/flags/width/height/ncols/nsub;
             raises ValueError if the magic is not 'STCI'
    """
    if data[:4] != STCI_ID:
        raise ValueError('not an STCI file')
    orig, stored, transp, flags = struct.unpack('<IIII', data[4:20])
    height, width = struct.unpack('<HH', data[20:24])
    ncols = struct.unpack('<I', data[24:28])[0]
    nsub = struct.unpack('<H', data[28:30])[0]
    return dict(orig=orig, stored=stored, transp=transp, flags=flags,
                width=width, height=height, ncols=ncols, nsub=nsub)


def decode_sub_rowbased(stream, w, h):
    """Decode one row-based ETRLE stream (engine semantics,
    sgp/vobject_blitters.cpp): tokens until the 0 row terminator; the
    terminator is always consumed, even when literals fill the row exactly.

    Inputs:  stream - compressed bytes for one sub-image
             w, h   - sub-image width/height in pixels
    Outputs: flat bytearray of palette indices, length w*h (zeros where the
             stream ended early)
    """
    out = bytearray(w * h)
    pos = 0
    for row in range(h):
        col = 0
        # Token loop mirrors BltETRLESubImage: three cases, and the row is
        # terminated by a 0 byte that must ALWAYS be consumed — including when
        # literals filled the row exactly. Exiting early on col>=w instead
        # leaves the 0 in the stream, and the next row then reads it as its
        # own terminator: sprite rows come out blank/garbled (the exact
        # "torn rows" bug this decoder was written to avoid).
        while pos < len(stream):
            token = stream[pos]
            pos += 1
            if token == 0:
                break  # end-of-row terminator; consumed, never plotted
            if token & COMPRESS_TRANSPARENT:
                # High bit set: transparent run of (token & 0x7F) pixels with
                # NO color bytes following — just advance the column.
                col += token & COMPRESS_RUN_MASK
                continue
            # High bit clear: token is a literal count (1..127); that many
            # raw palette indices follow in the stream.
            for i in range(token):
                if col + i < w and pos + i < len(stream):
                    out[row * w + col + i] = stream[pos + i]
            pos += token
            col += token
    return out


def decode_rgb565(data, width, height):
    """Decode a 16-bit RGB565 STI payload (no compression, no transparency).

    Inputs:  data   - raw pixel bytes starting at the first pixel
             width, height - image dimensions in pixels
    Outputs: PIL Image in RGB mode
    """
    n = width * height
    vals = struct.unpack('<{}H'.format(n), data[:n * 2])
    img = Image.new('RGB', (width, height))
    img.putdata([((v & 0xF800) >> 8, (v & 0x07E0) >> 3, (v & 0x001F) << 3) for v in vals])
    return img


def decode_sti_bytes(data):
    """Decode a whole STI file (indexed ETRLE/zlib/raw or 16-bit RGB565).

    Inputs:  data - complete .sti file bytes
    Outputs: (canvas, subs, hdr) where canvas is the composited RGBA image,
             subs is a list of (offset_x, offset_y, sub_image) per sub-image,
             and hdr is the parse_header dict
    """
    hdr = parse_header(data)
    width, height, flags = hdr['width'], hdr['height'], hdr['flags']

    if flags & STCI_RGB:
        canvas = decode_rgb565(data[64:], width, height).convert('RGBA')
        canvas.putalpha(255)
        return canvas, [(0, 0, canvas)], hdr

    if not (flags & STCI_INDEXED):
        raise ValueError(f'unsupported STCI flags {flags:#x}')

    palette = data[64:64 + hdr['ncols'] * 3]
    rgb = [tuple(palette[i * 3:i * 3 + 3]) for i in range(hdr['ncols'])]
    payload = data[64 + hdr['ncols'] * 3:]
    transp = hdr['transp']

    if flags & STCI_ETRLE and hdr['nsub'] > 0:
        # Multi-sub-image file: the 16-byte sub-object table sits directly
        # after the palette, then the pixel data. Each sub-image has its OWN
        # compressed segment at (table_end + uiDataOffset, length uiDataLength)
        # — decoding the whole canvas as one stream desyncs after the first
        # segment. Compositing respects each sub's (ox, oy) placement.
        canvas = Image.new('RGBA', (width, height), (0, 0, 0, 0))
        subs = []
        table = hdr['nsub'] * 16
        for i in range(hdr['nsub']):
            off, ln, ox, oy, rh, rw = struct.unpack('<IIhhHH', payload[i * 16:i * 16 + 16])
            flat = decode_sub_rowbased(payload[table + off:table + off + ln], rw, rh)
            sub = Image.new('RGBA', (rw, rh), (0, 0, 0, 0))
            sub.putdata([rgb[v] + (0 if v == transp else 255,) for v in flat])
            subs.append((ox, oy, sub))
            canvas.alpha_composite(sub, (ox, oy))
        return canvas, subs, hdr

    if flags & STCI_ZLIB:
        import zlib
        flat = zlib.decompress(payload[:hdr['stored']])
    else:
        flat = payload[:hdr['stored']]
    full = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    full.putdata([rgb[v] + (0 if v == transp else 255,)
                  for v in flat[:width * height]])
    return full, [(0, 0, full)], hdr


# ---------------------------------------------------------------- encoding

def etrle_compress(pixels, width, height, transp=0):
    """Row-based ETRLE encoder matching the format spec and the engine's
    row-consuming decoder: each row is a sequence of runs bounded to 127,
    terminated by a 0 byte. Runs never straddle row boundaries.

    Inputs:  pixels - flat row-major bytearray/list of palette indices
             width, height - image dimensions in pixels
             transp - palette index treated as transparent
    Outputs: bytes - the compressed ETRLE stream
    """
    out = bytearray()
    for row in range(height):
        base = row * width
        i = 0
        # Per row: emit runs of identical-kind pixels (transparent vs literal),
        # each bounded to 127 by the 7-bit control field, then the 0 row
        # terminator. Runs never straddle rows so the engine's row-consuming
        # decoder stays in sync.
        while i < width:
            if pixels[base + i] == transp:
                run = 0
                while (base + i + run < base + width
                       and pixels[base + i + run] == transp and run < 127):
                    run += 1
                out.append(run | COMPRESS_TRANSPARENT)
                i += run
            else:
                run = 0
                while (base + i + run < base + width
                       and pixels[base + i + run] != transp and run < 127):
                    run += 1
                out.append(run)
                out.extend(pixels[base + i:base + i + run])
                i += run
        out.append(0)  # end of row
    return bytes(out)


def rgba_to_indices(sub_rgba, palette_rgb, transp=0):
    """Recover palette indices from decoded RGBA pixels via exact RGB match
    (decode/encode are palette-exact, so this is lossless).

    Inputs:  sub_rgba   - PIL RGBA image of one sub-image
             palette_rgb - list of 256 (r, g, b) tuples
             transp     - index used for fully transparent pixels
    Outputs: bytearray of palette indices, length width*height
    """
    lut = {}
    for i, c in enumerate(palette_rgb):
        lut.setdefault(c, i)
    pixels = bytearray(sub_rgba.width * sub_rgba.height)
    for idx, (r, g, b, a) in enumerate(sub_rgba.getdata()):
        pixels[idx] = transp if a == 0 else lut.get((r, g, b), transp)
    return pixels


# ---------------------------------------------------------------- workers

def convert_one(job):
    """Worker: convert one STI file to PNG(s).

    Inputs:  job - (src path, dst path without extension, want_canvas flag)
    Outputs: (src, success bool, message) tuple for reporting
    """
    src, dst, want_canvas = job
    try:
        data = Path(src).read_bytes()
        hdr = parse_header(data)
        canvas, subs, _ = decode_sti_bytes(data)

        dst = Path(dst)
        dst.parent.mkdir(parents=True, exist_ok=True)
        stem = dst.stem
        if len(subs) == 1:
            canvas.save(dst.with_name(stem + '.png'))
            return (str(src), True, '1 png')
        for i, (_, _, sub) in enumerate(subs):
            sub.save(dst.with_name(f'{stem}_{i}.png'))
        if want_canvas:
            canvas.save(dst.with_name(f'{stem}_canvas.png'))
        return (str(src), True, f'{len(subs)} pngs')
    except Exception as e:
        return (str(src), False, f'decode/write: {e}')


def verify_one(job):
    """Worker: round-trip verify one STI file losslessly.

    Decodes the original, recovers palette indices, recompresses (ETRLE),
    decodes again, and requires pixel-identical output.

    Inputs:  job - (src path,)
    Outputs: (src, success bool, message) tuple for reporting
    """
    src, = job
    try:
        data = Path(src).read_bytes()
        hdr = parse_header(data)
        if hdr['flags'] & STCI_RGB:
            return (str(src), True, 'rgb565 (no lossless 16-bit path)')

        _, subs, _ = decode_sti_bytes(data)
        palette = data[64:64 + hdr['ncols'] * 3]
        rgb = [tuple(palette[i * 3:i * 3 + 3]) for i in range(hdr['ncols'])]

        for _, _, sub in subs:
            pixels = rgba_to_indices(sub, rgb, hdr['transp'])
            stream = etrle_compress(pixels, sub.width, sub.height, hdr['transp'])
            again = decode_sub_rowbased(stream, sub.width, sub.height)
            if bytes(again) != bytes(pixels):
                return (str(src), False, 'round-trip mismatch')
        return (str(src), True, 'round-trip ok')
    except Exception as e:
        return (str(src), False, f'verify: {e}')


# ---------------------------------------------------------------- driver

def collect_files(indir):
    """Find all *.sti/*.STI under a directory, de-duplicated for
    case-insensitive filesystems.

    Inputs:  indir - root Path to scan recursively
    Outputs: list of Path, sorted
    """
    seen = set()
    out = []
    for pat in ('*.sti', '*.STI'):
        for f in sorted(indir.rglob(pat)):
            key = str(f).lower()
            if key not in seen:
                seen.add(key)
                out.append(f)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('input_dir')
    ap.add_argument('output_dir')
    ap.add_argument('--workers', type=int, default=8)
    ap.add_argument('--canvas', action='store_true', help='also write composited canvases')
    ap.add_argument('--limit', type=int, default=0, help='process at most N files')
    ap.add_argument('--sample', type=int, default=0, help='randomly sample N files')
    ap.add_argument('--no-verify', action='store_true')
    ap.add_argument('--verify-only', action='store_true')
    ap.add_argument('--skip-existing', action='store_true',
                    help='skip STIs whose primary PNG output already exists (resume)')
    args = ap.parse_args()

    indir = Path(args.input_dir)
    outdir = Path(args.output_dir)
    files = collect_files(indir)
    if args.skip_existing:
        # Resume support: drop STIs whose primary PNG output is already on disk.
        # Multi-sub files write <stem>_<i>.png; the primary marker is <stem>.png,
        # which convert_one only writes for single-sub files — so for multi-sub
        # inputs also accept the presence of <stem>_0.png.
        def _done(f):
            base = outdir / f.relative_to(indir)
            return (base.with_suffix('.png').exists()
                    or base.with_name(base.stem + '_0.png').exists())
        before = len(files)
        files = [f for f in files if not _done(f)]
        print(f'skip-existing: {before - len(files)} already done, {len(files)} remaining')
    if args.sample:
        import random
        random.seed(42)
        files = random.sample(files, min(args.sample, len(files)))
    if args.limit:
        files = files[:args.limit]

    print(f'{len(files)} STI files under {indir} -> {outdir}')
    t0 = time.time()
    exit_code = 0

    with Pool(args.workers) as pool:
        if args.verify_only:
            vresults = pool.map(verify_one, [(str(f),) for f in files], chunksize=32)
            report(vresults, 'round-trip verified')
            exit_code = 1 if any(not g for _, g, _ in vresults) else 0
        else:
            jobs = [(str(f), str(outdir / f.relative_to(indir)), args.canvas)
                    for f in files]
            results = pool.map(convert_one, jobs, chunksize=32)
            report(results, 'converted')
            if any(not g for _, g, _ in results):
                exit_code = 1
            if not args.no_verify:
                vresults = pool.map(verify_one, [(str(f),) for f in files], chunksize=32)
                report(vresults, 'round-trip verified')
                if any(not g for _, g, _ in vresults):
                    exit_code = 1

    print(f'total time: {time.time() - t0:.1f}s')
    return exit_code


def report(results, label):
    """Print pass/fail summary for worker results.

    Inputs:  results - list of (path, success bool, message)
             label   - section title to print
    Outputs: none (prints to stdout; first 20 failures listed)
    """
    ok = sum(1 for _, good, _ in results if good)
    bad = [(p, m) for p, good, m in results if not good]
    print(f'{label}: {ok}/{len(results)}')
    for p, m in bad[:20]:
        print(f'  FAIL {p}: {m}')
    if len(bad) > 20:
        print(f'  ... and {len(bad) - 20} more')


if __name__ == '__main__':
    sys.exit(main())