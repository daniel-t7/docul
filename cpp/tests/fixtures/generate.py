#!/usr/bin/env python3
"""Regenerate the committed PDF test fixtures for the docul core.

Writes (into this script's directory):
  hello.pdf       — single page, one text line          (expect: 1 page)
  multipage.pdf   — 10 numbered pages                   (expect: 10 pages)
  encrypted.pdf   — 1 page, RC4 40-bit standard security handler
                     user password: docul-user, owner password: docul-owner
  landscape-rotated.pdf — 1 page with /Rotate 90       (displayed 842x595)
  thumbnail.pdf   — 1 page with an embedded /Thumb image (16x16 RGB)
  corrupt.pdf     — deterministic garbage bytes        (expect: rejected)
  empty.pdf       — zero bytes                          (expect: rejected)

The PDFs are built byte-by-byte with correct xref offsets so they parse
without relying on any parser's repair heuristics. Keep the outputs tiny
and ASCII-only — that's the point of fixtures. The encrypted file
implements PDF algorithms 3.2/3.3/3.4 (revision 2, RC4 40-bit) with the
stdlib only, so it decrypts in real PDF engines (verified against PDFium).
"""
import hashlib
import pathlib
import random
import struct

HERE = pathlib.Path(__file__).resolve().parent


def _build_pdf(objects, root_num=1):
    """Assemble numbered object bodies into a spec-correct PDF with xref."""
    out = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = {}
    for num in sorted(objects):
        offsets[num] = len(out)
        out += f"{num} 0 obj\n".encode() + objects[num] + b"\nendobj\n"

    xref_pos = len(out)
    count = max(objects) + 1
    out += f"xref\n0 {count}\n".encode()
    out += b"0000000000 65535 f \n"
    for num in range(1, count):
        out += f"{offsets[num]:010d} 00000 n \n".encode()
    out += (
        f"trailer\n<< /Size {count} /Root {root_num} 0 R >>\n"
        f"startxref\n{xref_pos}\n%%EOF\n"
    ).encode()
    return bytes(out)


def _thumbnail_image(size=16):
    """A tiny uncompressed DeviceRGB image, used as a page /Thumb."""
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            row += bytes(((x * 255) // (size - 1),
                          (y * 255) // (size - 1),
                          128))
        rows.append(bytes(row))
    pixels = b"".join(rows)
    return (
        f"<< /Type /XObject /Subtype /Image /Width {size} /Height {size} "
        f"/ColorSpace /DeviceRGB /BitsPerComponent 8 /Length {len(pixels)} >>\n"
        f"stream\n"
    ).encode() + pixels + b"\nendstream"


def make_document(pages, w=595, h=842):
    """Build a PDF from page specs: {text, y?, rotate?, thumb?}."""
    n = len(pages)
    font_num = 3 + n
    objs = {}

    objs[1] = b"<< /Type /Catalog /Pages 2 0 R >>"
    kids = " ".join(f"{3 + i} 0 R" for i in range(n))
    objs[2] = f"<< /Type /Pages /Kids [{kids}] /Count {n} >>".encode()

    next_num = font_num + 1
    for i, spec in enumerate(pages):
        page_num = 3 + i
        content_num = next_num
        next_num += 1
        entries = [
            "/Type /Page",
            "/Parent 2 0 R",
            f"/MediaBox [0 0 {w} {h}]",
            f"/Resources << /Font << /F1 {font_num} 0 R >> >>",
            f"/Contents {content_num} 0 R",
        ]
        if spec.get("rotate"):
            entries.append(f"/Rotate {spec['rotate']}")
        if spec.get("thumb"):
            thumb_num = next_num
            next_num += 1
            objs[thumb_num] = _thumbnail_image()
            entries.append(f"/Thumb {thumb_num} 0 R")
        objs[page_num] = ("<< " + " ".join(entries) + " >>").encode()

        y = spec.get("y", h - 72)
        stream = f"BT /F1 24 Tf 72 {y} Td ({spec['text']}) Tj ET".encode()
        objs[content_num] = (
            b"<< /Length %d >>\nstream\n" % len(stream) + stream + b"\nendstream"
        )

    objs[font_num] = b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
    return _build_pdf(objs)


def make_pdf(page_texts, w=595, h=842):
    """Build a minimal, spec-correct single-font PDF containing page_texts."""
    return make_document([{"text": text} for text in page_texts], w, h)


def main():
    (HERE / "hello.pdf").write_bytes(make_pdf(["Hello docul"]))
    (HERE / "multipage.pdf").write_bytes(
        make_pdf([f"docul fixture — page {i} of 10" for i in range(1, 11)])
    )
    (HERE / "encrypted.pdf").write_bytes(
        make_encrypted_pdf("docul-user", "docul-owner")
    )
    (HERE / "landscape-rotated.pdf").write_bytes(
        make_document([{"text": "Rotated docul", "rotate": 90}])
    )
    (HERE / "thumbnail.pdf").write_bytes(
        make_document([{"text": "Embedded thumbnail", "thumb": True}])
    )

    rng = random.Random(0xD0C1)  # deterministic garbage
    (HERE / "corrupt.pdf").write_bytes(
        bytes(rng.randrange(256) for _ in range(2048))
    )
    (HERE / "empty.pdf").write_bytes(b"")

    names = (
        "hello.pdf",
        "multipage.pdf",
        "encrypted.pdf",
        "landscape-rotated.pdf",
        "thumbnail.pdf",
        "corrupt.pdf",
        "empty.pdf",
    )
    for name in names:
        size = (HERE / name).stat().st_size
        print(f"generated {name} ({size} bytes)")


# --- encryption (PDF algorithms 3.2 / 3.3 / 3.4, revision 2, RC4 40-bit) ----

# The fixed 32-byte password padding string (PDF 32000-1, Algorithm 3.2).
_PWD_PADDING = bytes([
    0x28, 0xBF, 0x4E, 0x5E, 0x4E, 0x75, 0x8A, 0x41, 0x64, 0x00, 0x4E, 0x56,
    0xFF, 0xFA, 0x01, 0x08, 0x2E, 0x2E, 0x00, 0xB6, 0xD0, 0x68, 0x3E, 0x80,
    0x2F, 0x0C, 0xA9, 0xFE, 0x64, 0x53, 0x69, 0x7A,
])


def _rc4(key, data):
    S = list(range(256))
    j = 0
    for i in range(256):
        j = (j + S[i] + key[i % len(key)]) % 256
        S[i], S[j] = S[j], S[i]
    out = bytearray()
    i = j = 0
    for c in data:
        i = (i + 1) % 256
        j = (j + S[i]) % 256
        S[i], S[j] = S[j], S[i]
        out.append(c ^ S[(S[i] + S[j]) % 256])
    return bytes(out)


def _pad_password(password):
    raw = password.encode("latin-1")
    return (raw + _PWD_PADDING)[:32]


def _security_entries(user_pw, owner_pw, file_id, permissions=-1):
    padded_user = _pad_password(user_pw)
    padded_owner = _pad_password(owner_pw or user_pw)
    # Algorithm 3.3 — owner entry (R=2: single MD5, key = first 5 bytes).
    owner_key = hashlib.md5(padded_owner).digest()[:5]
    owner_entry = _rc4(owner_key, padded_user)
    # Algorithm 3.2 — file encryption key (R=2: single MD5 over the
    # concatenated inputs, key = first 5 bytes for 40-bit).
    p_le = struct.pack("<I", permissions & 0xFFFFFFFF)
    file_key = hashlib.md5(padded_user + owner_entry + p_le + file_id).digest()[:5]
    # Algorithm 3.4 — user entry (R=2: RC4 of the padding with the file key).
    user_entry = _rc4(file_key, _PWD_PADDING)
    return file_key, owner_entry, user_entry


def _object_key(file_key, objnum, gennum=0):
    # Algorithm 3.1 — per-object key: MD5(file_key || objnum LE-3 || gen LE-2),
    # first min(keylen + 5, 16) bytes = 10 for 40-bit.
    data = file_key + struct.pack("<I", objnum)[:3] + struct.pack("<H", gennum)
    return hashlib.md5(data).digest()[:10]


def make_encrypted_pdf(user_pw, owner_pw, w=595, h=842):
    """One-page PDF with the standard security handler (V1/R2, RC4 40-bit)."""
    file_id = bytes.fromhex("D0C1D0C1D0C1D0C1D0C1D0C1D0C1D0C1")
    file_key, owner_entry, user_entry = _security_entries(user_pw, owner_pw, file_id)

    content = b"BT /F1 24 Tf 72 770 Td (Secret docul page) Tj ET"
    encrypted_content = _rc4(_object_key(file_key, 5), content)

    objs = {
        1: b"<< /Type /Catalog /Pages 2 0 R >>",
        2: b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        3: (f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {w} {h}] "
            f"/Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>").encode(),
        4: b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        5: (b"<< /Length %d >>\nstream\n" % len(encrypted_content)
            + encrypted_content + b"\nendstream"),
        # The encryption dictionary's own strings are never encrypted.
        6: (b"<< /Filter /Standard /V 1 /R 2 "
            b"/O <" + owner_entry.hex().encode() + b"> "
            b"/U <" + user_entry.hex().encode() + b"> "
            b"/P -1 >>"),
    }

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
    id_hex = file_id.hex()  # str for the f-string below
    out += (f"trailer\n<< /Size {count} /Root 1 0 R /Encrypt 6 0 R "
            f"/ID [<{id_hex}> <{id_hex}>] >>\n"
            f"startxref\n{xref_pos}\n%%EOF\n").encode()
    return bytes(out)


if __name__ == "__main__":
    main()
