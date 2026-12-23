"""Every product profile is one header with one include guard.

products/cast_device.h held two complete profiles, one after the other, with
the same guard. The compiler skipped the second, so editing it did nothing.
"""

import re
from pathlib import Path

PRODUCTS = Path(__file__).resolve().parents[2] / "products"


def test_each_profile_defines_its_name_once():
    headers = sorted(PRODUCTS.glob("*.h"))
    assert headers, "no product profiles found"
    wrong = {}
    for header in headers:
        text = header.read_text(encoding="utf-8")
        names = re.findall(r"^#define\s+EOS_PRODUCT_NAME\b", text, re.M)
        if len(names) > 1:
            wrong[header.name] = len(names)
    assert not wrong, f"profiles that define EOS_PRODUCT_NAME more than once: {wrong}"
