# CLAUDE.md

This file provides guidance to Claude Code when working with code in this repository. See
[LCC_NODE_STANDARD.md](../LCC_RPiPico_Common/LCC_NODE_STANDARD.md) for cross-project conventions
(toolchain, board versioning, dual-core contract, CDI/EEPROM handling, naming), and
[logic_node_spec.md](../LCC_RPiPico_Common/logic_node_spec.md) for what this node does. Section numbers in the
logic files' comments are the specification's. This file documents only what is specific to this node.

## Build Environment
- **Board family/revision**: v3.x Node board, `LCC_BOARD_NODE_V30` (`ProjectConfig.h`), Pico 2
- **Node Standard revision**: 35 (`StandardVersion.h`); SNIP software version 35.1, mirrored in `CDI.xml`
- Libraries: `ACAN2517` and `I2C_EEPROM` only. No `LibPrintf`: its `printf` macro breaks `Serial.printf`, which
  this node uses
- **After any change run** `py -3 test/run_tests.py` (two minutes, no board needed). Then compile for the Pico

## Architecture

An OpenLCB (LCC) node that runs 64 conditionals: events in, events out. The logic is plain C without Arduino
or LCC includes, so that it runs in PC tests.

### Key Module Responsibilities

| File | Role |
|---|---|
| [logic_engine.c](logic_engine.c) | The conditionals. **A copy:** change it in `LCC_RPiPico_Common/logic_engine`, run its tests, and copy it here |
| [logic_node.c](logic_node.c) | Around the engine: event lists, startup questions, saved states, status page |
| [logic_settings.h](logic_settings.h) | The settings as stored, with the map of §7.1 |
| [callbacks.cpp](callbacks.cpp) | The only place where the LCC library and the logic meet |
| [config_mem_helper.cpp](config_mem_helper.cpp) | Settings on the chip and in memory; `static_assert`s them against `cdi_layout.h` |
| [LCC_RPiPico_Logic.ino](LCC_RPiPico_Logic.ino) | Boot, console, `loop()` |
| [src/pico/rpi_pico_drivers.cpp](src/pico/rpi_pico_drivers.cpp) | As on the other nodes, plus whole-page writes and the chip size check |
| [test/test_firmware.cpp](test/test_firmware.cpp) | Includes the `.ino` and runs `setup()` and `loop()` on a simulated board and bus |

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
- **`CDI.xml` changes** regenerate `_cdi_data[]` in `openlcb_user_config.c` and `cdi_layout.h`, with
  `cdi_to_c_array.py` in Common. The PC tests check both. Bump `EEPROM_VERSION` only if something stored moves.
- Lines, clock times and the fast clock (§5) have their place in `logic_settings.h` but are not in `CDI.xml` and do
  nothing yet. Broadcast time isn't compiled in.
- Don't copy code from `ESP32MRNSketches`: its `Logic.h`/`Logic.cpp` are GPL.
