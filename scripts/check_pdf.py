"""Independent structural PDF checks for Omega Calendar Studio.
Uses PyMuPDF (fitz) when installed; falls back to lightweight stdlib checks otherwise.
Adapted from Omega-Press/docs/CheckPDF.py. This is not a formal PDF/X certification.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path


def inspect_stdlib(file_path: Path) -> dict:
    raw = file_path.read_bytes()
    findings = []
    if not raw.startswith(b"%PDF-"):
        findings.append("Missing %PDF- header")
    if b"/Encrypt" in raw:
        findings.append("Expected an unencrypted PDF")
    if b"/MediaBox" not in raw:
        findings.append("Missing /MediaBox")
    if b"/TrimBox" not in raw:
        findings.append("Missing /TrimBox")
    if b"/BleedBox" not in raw:
        findings.append("Missing /BleedBox")
    has_cmyk = bool(re.search(rb"\b(k|K)\b", raw)) or b"DeviceCMYK" in raw
    if not has_cmyk:
        findings.append("No DeviceCMYK operators detected")
    pages = len(re.findall(rb"/Type\s*/Page\b(?!s)", raw))
    return {
        "file": file_path.name,
        "sha256": hashlib.sha256(raw).hexdigest(),
        "pages": pages,
        "parser": "stdlib",
        "findings": findings,
        "scope": "Lightweight structural checks only. Install PyMuPDF for full box/font/render verification.",
    }


def inspect(file_path: Path) -> dict:
    try:
        import fitz  # type: ignore
    except ImportError:
        return inspect_stdlib(file_path)

    doc = fitz.open(file_path)
    findings = []

    def check(condition: bool, message: str) -> None:
        if not condition:
            findings.append(message)

    check(doc.is_pdf and not doc.needs_pass, "Expected an unencrypted PDF")
    check(not doc.is_repaired, "Parser repaired the file")
    check(doc.embfile_count() == 0, "Unexpected embedded attachment")

    fonts = set()
    for page in doc:
        label = f"Page {page.number + 1} "
        check(
            any(doc.xref_get_key(page.xref, k)[0] != "null" for k in ("TrimBox", "ArtBox")),
            label + "needs a trim or art box",
        )
        check(
            page.mediabox.contains(page.bleedbox) and page.bleedbox.contains(page.trimbox),
            label + "trim/bleed/media boxes must be nested",
        )
        for font in page.get_fonts():
            if font[0] not in fonts:
                check(bool(font[0]) and bool(doc.extract_font(font[0])[-1]), label + "check embedded font " + font[3])
                fonts.add(font[0])
        page.get_pixmap(matrix=fitz.Matrix(0.25, 0.25))

    return {
        "file": file_path.name,
        "sha256": hashlib.sha256(file_path.read_bytes()).hexdigest(),
        "pages": len(doc),
        "fonts": len(fonts),
        "parser": "pymupdf",
        "findings": findings,
        "scope": "Structural checks only. Run an independent PDF/X-4 compliance profile before commercial release.",
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    report = inspect(parser.parse_args().file)
    print(json.dumps(report, indent=2))
    raise SystemExit(bool(report["findings"]))
