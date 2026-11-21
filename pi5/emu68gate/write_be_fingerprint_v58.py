#!/usr/bin/env python3
from pathlib import Path
import hashlib
import sys

src, dst = Path(sys.argv[1]), Path(sys.argv[2])
digest = hashlib.sha256(src.read_bytes()).hexdigest()
header = (
    '#ifndef FRF_BE_FINGERPRINT_V56_H\n'
    '#define FRF_BE_FINGERPRINT_V56_H\n'
    f'#define FRF_BE_FINGERPRINT_SHA256_HIGH64 UINT64_C(0x{digest[:16]})\n'
    f'#define FRF_BE_FINGERPRINT_SHA256_STRING "{digest}"\n'
    '#endif\n'
)
dst.write_text(header)
print('BE_PAYLOAD_SHA256', digest)
