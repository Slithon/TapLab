from pathlib import Path
import secrets
p=Path(__file__).resolve().parent/"Smart_safe.cydsn/taplab/seed.h"
p.write_text("static const uint8_t tl_seed[32] = {"+",".join(map(str,secrets.token_bytes(32)))+"};\n",encoding="ascii")
print("TapLab seed ready. Keep seed.h and firmware private. Clean and Build now.")
