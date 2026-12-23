# UniKey engine (ukengine + vnconv)

Copyright (C) 1998-2005 Pham Kim Long and UniKey contributors, http://unikey.org

Taken from the `unikey/` directory of https://github.com/fcitx/fcitx-unikey.
Each source file keeps its original licence header (GPL-2.0-or-later or
LGPL-2.0-or-later, see `COPYING.LGPL` and `../LICENSE`).

## Changes made for Pikeyni (2026-12-23)

- Headers: removed `__declspec(dllimport/dllexport)`; the engine is linked statically.
- `keycons.h`: removed the unused Win32 `UnikeySysInfo` struct.
- `mactab.cpp/.h`: always use `fopen` with UTF-8 paths.
- `unikey.cpp/.h`: added `UnikeySetVietMode`.
- `ukengine.cpp`: a macro typed in lower case keeps the case it was defined with.
