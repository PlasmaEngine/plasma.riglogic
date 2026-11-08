# OpenRigLogic snapshot

| | |
| --- | --- |
| Upstream | https://github.com/EpicGames/OpenRigLogic |
| Branch | `5.8` (Epic's production branch; `main` is experimental) |
| Commit | `d3d329bbd6992ac38adc1c1b24203ceb998f75c0` |
| Commit message | Import RigLogic v13.2.9-hotfix2 (UE5.8.5) snapshot |
| Commit date | 2026-10-23 |
| Library version | RigLogic 13.2.9 (`include/riglogic/version/Version.h`) |
| Licence | MIT, see `LICENSE` (Copyright (c) 2026 Epic Games, Inc.) |

Only `include/` and `src/` are vendored, byte-identical to the commit above. The CMake project, tests,
benchmarks, Python bindings and examples are not needed to build the package and are not copied.

The OpenRigLogic sample assets and the MetaHuman Faceboard Control Rig are separate content under the Fab
Standard License and are not part of this package.

`TRADEMARKS.md` is Epic's trademark notice, copied unchanged.

## Updating

1. `git clone -b 5.8 https://github.com/EpicGames/OpenRigLogic.git`
2. Replace `include/` and `src/` here with the new snapshot.
3. Update the commit, date and version above.
4. Rebuild and run `RigLogicTest` (it checks the evaluator against stored upstream reference outputs).
