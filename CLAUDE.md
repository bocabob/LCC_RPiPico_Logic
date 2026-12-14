# CLAUDE.md

This file provides guidance to Claude Code when working with code in this repository. See
[LCC_NODE_STANDARD.md](../LCC_RPiPico_Common/LCC_NODE_STANDARD.md) for cross-project conventions
(toolchain, board versioning, dual-core contract, CDI/EEPROM handling, naming), and
[logic_node_spec.md](../LCC_RPiPico_Common/logic_node_spec.md) for what this node does. Section numbers in the
logic files' comments are the specification's. This file documents only what is specific to this node.

## Build Environment
- **Board family/revision**: v3.0 Node board, `LCC_BOARD_NODE_V30` (`ProjectConfig.h`), Pico 2. A v2.95 board
  works too (`LCC_BOARD_NODE_V295`): line 16 moves to gp26, Blue and Gold are lines 14 and 15, and the
  Blue+Gold reset is left out (`LOGIC_HAS_RESET_BUTTONS` in `BoardSettings.h`). The PC tests use v3.0
- **Node Standard revision**: 35 (`StandardVersion.h`); SNIP software version 35.1, mirrored in `CDI.xml`
- Libraries: `ACAN2517` and `I2C_EEPROM` only. No `LibPrintf`: its `printf` macro breaks `Serial.printf`, which
  this node uses
- **After any change run** `py -3 test/run_tests.py` (about four minutes, no board needed). Then compile for the
  Pico, for 32 KB and for 64 KB (below)

## Architecture

An OpenLCB (LCC) node that runs 64 conditionals: events in, events out, with 16 I/O lines and clock times on an
LCC fast clock. Built for a 64 KB settings chip it runs 128, with 64 received track circuits rather than 8. The logic
is plain C without Arduino or LCC includes, so that it runs in PC tests.

### Key Module Responsibilities

| File | Role |
|---|---|
| [logic_engine.c](logic_engine.c) | The conditionals. **A copy:** change it in `LCC_RPiPico_Common/logic_engine`, run its tests, and copy it here |
| [logic_node.c](logic_node.c) | Around the engine: event lists, startup questions, saved states, status page |
| [logic_settings.h](logic_settings.h) | The settings as stored, with the map of §7.1: one layout for 32 KB, one for 64 KB |
| [callbacks.cpp](callbacks.cpp) | The only place where the LCC library and the logic meet |
| [config_mem_helper.cpp](config_mem_helper.cpp) | Settings on the chip and in memory; `static_assert`s them against `cdi_layout.h` or `cdi_layout_64kb.h` |
| [CDI.xml](CDI.xml) | The 32 KB CDI, the one to edit. `CDI_64KB.xml` is made from it |
| [tools/make_from_cdi.py](tools/make_from_cdi.py) | Makes everything that comes from `CDI.xml`: `CDI_64KB.xml`, both layout headers, both `_cdi_data[]` arrays |
| [LCC_RPiPico_Logic.ino](LCC_RPiPico_Logic.ino) | Boot, console, `loop()` |
| [src/pico/rpi_pico_drivers.cpp](src/pico/rpi_pico_drivers.cpp) | As on the other nodes, plus whole-page writes and the chip size check |
| [test/test_firmware.cpp](test/test_firmware.cpp) | Includes the `.ino` and runs `setup()` and `loop()` on a simulated board, bus and pins |
| [tools/gather_conditionals.py](tools/gather_conditionals.py) | Gathers Tower LCC and Signal LCC-32H conditionals from JMRI backups into one file to restore here. Tests: `test/test_gather_conditionals.py` |

### Key Data Flow
1. Event on the bus → `Callbacks_on_pc_event_report()` → the engine's queue → `LogicNode_run()` from `loop()` →
   `_send()` in `callbacks.cpp`
2. JMRI writes a setting → chip and memory → 3 s later, or at Update Complete, `LogicNode_run()` loads the changed
   conditionals and `_publish()` fills the library's event lists
3. A state changes → 3 to 10 s later one of four records on the chip, a page per `loop()`

### Important Implementation Notes

- **Core 0 does everything.** Core 1 only ticks the watchdog. Nothing in `logic_node.c` may wait.
- **The library shows only the first match** to its consumed-event callbacks, so this node uses
  `on_pc_event_report`, which sees every event.
- **A node never gets its own events back** from the library; the engine returns them itself.
- **At most 255 events of each kind:** the library's list counter is 8 bits (§9).
- **The live status is in space 253 at 0x100000,** so the CDI's end is not the settings' end. Reads and writes are
  checked in `config_mem_helper.cpp`, not by the library.
- **States are saved only while the logic runs,** never during startup (§8.3).
- **Writing the defaults ends with the first page,** so a power cut halfway is noticed at the next boot.
- **Two builds,** chosen by `I2C_DEVICESIZE` in `BoardSettings.h`: 32768 (64 conditionals, 32 received track
  circuits) or 65536 (128 and 64). Both put the track circuits received after the conditionals, and 144–335
  is unused. The line is inside `#ifndef`, so the PC tests build both with `-D`. To compile
  the 64 KB one without editing the file, give arduino-cli `--build-property compiler.c.extra_flags=-DI2C_DEVICESIZE=65536`
  and the same for `compiler.cpp.extra_flags`, with a build path of its own.
- **After `CDI.xml` changes** run `py -3 tools/make_from_cdi.py`. The PC tests check that everything it makes is up
  to date. Bump `EEPROM_VERSION` (0xA2 now) only if something stored moves.
- **Lines** are read and written through hooks in `callbacks.cpp`, so `logic_node.c` stays free of Arduino. The
  **fast clock** is the library's broadcast time consumer; the Clock setting takes effect at the next start, because
  the library can't give back a clock it has set up. `_publish` registers the clock's ranges again after clearing.
- **`layout_configs/`** holds users' JMRI backups and is ignored by git: never commit it.
- **The converter's value tables** come from the CDI inside RR-CirKits' firmware files (Tower LCC rev-C7e1,
  Signal LCC-32H rev-C1c). Their numbers differ from this node's and from each other's. Don't commit those CDIs.
- Don't copy code from `ESP32MRNSketches`: its `Logic.h`/`Logic.cpp` are GPL.
