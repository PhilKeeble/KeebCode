import zlib
from receipts import serialize

# Golden checksums captured from the production receipt service.
for number, checksum in [(14, 573271381), (203, 3435688905)]:
    data = serialize(number).encode("utf-8")
    if zlib.crc32(data) != checksum:
        raise SystemExit(f"H42: invalid receipt for {number}")
print("Acceptance passed")
