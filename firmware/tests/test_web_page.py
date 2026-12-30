"""No browser toolchain required for the embedded asset consistency check."""
import gzip
import re
from pathlib import Path
root=Path(__file__).resolve().parents[1]
html=(root/'web/index.html').read_bytes()
header=(root/'src/web_page_gzip.h').read_text()
payload=bytes(int(v,16) for v in re.findall(r'0x([0-9a-f]{2})',header))
assert gzip.decompress(payload)==html
assert len(payload)<16384
assert b'https://eddwatts.github.io/ESP32-Web-Flasher/' in html
assert b'X-PCStats-Key' in html
assert b'innerHTML' not in html
print(f"PASS web page gzip integrity ({len(payload)} bytes), local API and no innerHTML injection")
