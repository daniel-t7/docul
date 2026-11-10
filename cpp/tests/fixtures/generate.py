#!/usr/bin/env python3
"""Regenerate the committed PDF test fixtures for the docul core.

Writes (into this script's directory):
  hello.pdf       — single page, one text line          (expect: 1 page)
  multipage.pdf   — 10 numbered pages                   (expect: 10 pages)
  corrupt.pdf     — deterministic garbage bytes        (expect: rejected)
  empty.pdf       — zero bytes                          (expect: rejected)

The PDFs are built byte-by-byte with correct xref offsets so they parse
without relying on any parser's repair heuristics. Keep the outputs tiny
and ASCII-only (no Unicode, no encryption) — that's the point of fixtures.
"""
import pathlib
import random

HERE = pathlib.Path(__file__).resolve().parent


def make_pdf(page_texts, w=595, h=842):
    """Build a minimal, spec-correct single-font PDF containing page_texts."""
    n = len(page_texts)
    font_num = 3 + n
    objs = {}

    objs[1] = b"<< /Type /Catalog /Pages 2 0 R >>"
    kids = " ".join(f"{3 + i} 0 R" for i in range(n))
    objs[2] = f"<< /Type /Pages /Kids [{kids}] /Count {n} >>".encode()

    streams = []
    for i, text in enumerate(page_texts):
        page_num = 3 + i
        content_num = font_num + 1 + i
        objs[page_num] = (
            f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {w} {h}] "
            f"/Resources << /Font << /F1 {font_num} 0 R >> >> "
            f"/Contents {content_num} 0 R >>"
        ).encode()
        stream = f"BT /F1 24 Tf 72 {h - 72} Td ({text}) Tj ET".encode()
        streams.append((content_num, stream))

    objs[font_num] = b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
    for content_num, stream in streams:
        objs[content_num] = (
            b"<< /Length %d >>\nstream\n" % len(stream) + stream + b"\nendstream"
        )

    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = {}
    for num in sorted(objs):
        offsets[num] = len(out)
        out += f"{num} 0 obj\n".encode() + objs[num] + b"\nendobj\n"

    xref_pos = len(out)
    count = max(objs) + 1
    out += f"xref\n0 {count}\n".encode()
    out += b"0000000000 65535 f \n"
    for num in range(1, count):
        out += f"{offsets[num]:010d} 00000 n \n".encode()
    out += (
        f"trailer\n<< /Size {count} /Root 1 0 R >>\nstartxref\n{xref_pos}\n%%EOF\n"
    ).encode()
    return bytes(out)


def main():
    (HERE / "hello.pdf").write_bytes(make_pdf(["Hello docul"]))
    (HERE / "multipage.pdf").write_bytes(
        make_pdf([f"docul fixture — page {i} of 10" for i in range(1, 11)])
    )

    rng = random.Random(0xD0C1)  # deterministic garbage
    (HERE / "corrupt.pdf").write_bytes(
        bytes(rng.randrange(256) for _ in range(2048))
    )
    (HERE / "empty.pdf").write_bytes(b"")

    for name in ("hello.pdf", "multipage.pdf", "corrupt.pdf", "empty.pdf"):
        size = (HERE / name).stat().st_size
        print(f"generated {name} ({size} bytes)")


if __name__ == "__main__":
    main()
