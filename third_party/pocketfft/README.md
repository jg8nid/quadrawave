# PocketFFT (vendored dependency)

Upstream: https://github.com/mreineck/pocketfft/tree/cpp

The following files were retrieved from the upstream `cpp` branch on
2026-12-23 (JST), and are included without modification. The hashes identify
the exact vendored snapshot; normal builds never fetch from the network.

| File | SHA-256 |
| --- | --- |
| `pocketfft_hdronly.h` | `c24d4e4ad1bc3a4b58fe658b90f3675588d5cb73787fb728e439fa1135c1fe5d` |
| `LICENSE.md` | `a85ca13fdf90160b64a0698215868c13b74d835ad0a4e2ba44713b8c5058a056` |

License: BSD-3-Clause. `NOTICE.txt` reproduces the complete copyright and
license block at the start of the supplied header, which lists additional
copyright holders beyond those in the upstream `LICENSE.md`. Both notices
must accompany binary redistributions. CMake installs them under
`share/doc/quadrawave/pocketfft`.

Only `src/spectrum_analyzer.cpp` directly includes this header. The build
uses a small plan cache and disables PocketFFT's internal multithreading.
