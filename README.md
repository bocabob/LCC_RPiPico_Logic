# LCC_RPiPico_Logic

An OpenLCB (LCC) node that holds a layout's logic. It listens to events on the LCC bus and answers
with other events: a signal aspect from block detectors, a crossing gate from an approach detector,
a route from one button. It uses the conditionals that Tower LCC and Signal LCC users already know,
64 of them in one node, set up from JMRI.

**Status (2026-12-13):** the whole [Bench test](#bench-test) passed on one board: a signal mast and a
crossing gate set up and run from JMRI, their states after a power cut, the buttons, the watchdog and the
upgrade over LCC. Lines and clock times come in phase L3.

What it does exactly is in
[`logic_node_spec.md`](../LCC_RPiPico_Common/logic_node_spec.md) in `LCC_RPiPico_Common`, the folder that
must sit next to this one. The conventions shared with the other nodes are in
[`LCC_NODE_STANDARD.md`](../LCC_RPiPico_Common/LCC_NODE_STANDARD.md) there.

**Authors:** Jim Kueneman, Bob Gamble
**Credit:** the conditional model and the names of its settings come from the Tower LCC and Signal LCC
manuals by RR-CirKits, Inc. This is an independent implementation written from those manuals.
**Node ID range:** `05.01.01.01.94.xx`, assigned to Bob Gamble / Southern Piedmont

---

## Safety

This is a hobby project, not a certified product. It has had no FCC or other compliance testing,
it is not a toy, and it comes with no warranty ([LICENSE](LICENSE)). Build and run it at your own
risk.

- **Not for safety interlocks.** A lost event or a power cut can make any event-driven logic wrong.
  Turntable limits, booster shutdown and similar protection belong in the node that does the work.
- **Power:** use listed (UL or ETL) supplies, and fuse each supply's output for the wiring it feeds.
- **LCC bus power:** if the node feeds the bus, follow the bus power rules in the
  [Node Standard](https://github.com/bocabob/LCC_RPiPico_Common/blob/master/LCC_NODE_STANDARD.md): inject
  only from a 9–15 V supply that powers nothing else, never from a track, motor or LED supply.
- **USB is for the bench:** flashing and the serial console. A USB cable to a mains-powered PC ties
  the PC's ground to the node's, and through the LCC bus to the layout's, which can create a ground
  loop. On the layout, configure the node over the LCC bus.

---

## What it does

- **64 conditionals.** Each has two variables set by events, a function that combines them, a delay and
  four actions that send events. Consecutive conditionals can form a group, such as a signal mast.
- **Track circuits** that work with Signal LCC nodes: eight received, eight sent.
- **A variable can also watch** another conditional, or the end of startup.
- **States survive a power cut,** and at startup the node asks the layout what changed meanwhile.
- **Live status in JMRI:** every variable, result and running delay.
- **Event loops are stopped** instead of flooding the bus, and the status page names the conditional.

**Not yet** (phase L3 of the specification): the 16 I/O lines, clock times, and track circuits tried with
a real Signal LCC. The settings for lines and clock times already have their place on the chip, but
JMRI doesn't show them.

---

## Hardware

A v3.x Node board with a Pico 2. No breakout board, and nothing connected to IO1 to IO3.

| Part | Details |
|---|---|
| CAN controller | MCP2517/2518FD on SPI0 (gp0–4) |
| Settings chip | 24LC256 (32 KB) on I2C1 (gp6/7), address `0x50`, at 400 kHz |
| Blue and Gold buttons | gp5 and gp28: factory reset, held together at power-up |

The node checks the settings chip at every start. If it doesn't answer or isn't 32 KB, the logic
stays stopped, and the console and the status page say so.

---

## Setting it up in JMRI

Open the node's configuration window. After a firmware update, clear JMRI's CDI cache first, or it may show
the old layout.

| Segment | Settings |
|---|---|
| Node | Name and description |
| Reset Control | "Clear everything back to factory defaults" does that at the next restart |
| Logic Settings | At Startup, Wait for Answers |
| Track Circuits Received | For each one, the sending circuit's Stop event |
| Track Circuits Sent | Eight events for each circuit, to copy into actions |
| Conditionals | 64, below |
| Live Status | Read-only. Read it again to see changes |

Changes take effect 3 seconds after the last write, or at once with JMRI's "Update Complete". Conditionals
you didn't change keep their states and delays.

Every event setting starts with its own event ID, so you can use them as they are or paste others
over them. Only events in use are announced on the bus.

### A conditional

| Setting | Meaning |
|---|---|
| Group Function | Blocked: not used. Group, Group, ... Last: one group. Last (Single): on its own |
| Variable 1 and 2 | True after one event, false after another. Trigger says whether a change, every event or nothing about this variable makes the conditional look again |
| Logic Function | How the two combine. `V1 only` needs just the first; `null => true` is always true |
| Action when True / False | Whether to send this conditional's actions, and whether to go on with the next one in the group |
| Delay | For the actions sent after a delay. Retriggerable starts it over |
| Actions 1–4 | When to send, and which event |

Two things to know:
- **Nothing is sent when nothing changed.** A mast that shows red stays quiet until another aspect applies.
- **`Action when False` starts as "Evaluate Next",** which sends nothing. Choose a "Send" there when you want
  events for false too.

### Example: a three-aspect mast

Block B is right behind the signal, block C is the next one. One group of three:

| | Group Function | Variable 1 | Logic Function | Action 1, Immediately |
|---|---|---|---|---|
| Conditional 1 | Group | B occupied / B clear | V1 only | Red |
| Conditional 2 | Group | C occupied / C clear | V1 only | Yellow |
| Conditional 3 | Last (Single) | | null => true | Green |

---

## Bench test

All five parts passed on 2026-12-13, on one board.

Use a bench bus with no layout on it: node, JMRI's adapter, and power. Event numbers below are the last
two bytes of the node's own event IDs, so `10.04` on node `05.01.01.01.94.22` means
`05.01.01.01.94.22.10.04`. They are the IDs each setting starts with.

In JMRI, send events with "Send Event Produced" in the window *Send CAN Frames and OpenLCB Messages*, and
watch them in the OpenLCB Monitor.

**A. First start**
1. Flash it over USB. At the first start it writes its defaults, also on a board that was another node
   before: **that board's settings are lost**, so save them from JMRI first if you need them.
2. Give it its node ID: `N` and 12 digits on the console, then `Y`. Use one that no other node has. A
   board that already had an ID keeps it. Giving it another one sets everything back to the defaults.
3. Type `v`. It must say `0 of 9472 bytes differ`. Type it ten times. If it ever differs, set `I2C_CLOCK_HZ`
   to `100000` in [`BoardSettings.h`](BoardSettings.h) and note it: the pull-ups are then too weak for 400 kHz.
4. Open the node's configuration in JMRI. Check that Live Status can be read, says `Running`, and can't
   be changed.

**B. The mast.** Leave all events as they are and set:
- Conditional 1: Group Function `Group`, Logic Function `V1 only`, Action 1 Send `Immediately`
- Conditional 2: the same
- Conditional 3: Group Function `Last (Single)`, Logic Function `null => true`, Action 1 Send `Immediately`

| Send | Meaning | The node sends |
|---|---|---|
| `10.01` | B clear | `10.14` green |
| `10.08` | C occupied | `10.0C` yellow |
| `10.00` | B occupied | `10.04` red |
| `10.09` | C clear | nothing |
| `10.01` | B clear | `10.14` green |

**C. The crossing gate.** Conditionals 4, 5 and 6 are all `Last (Single)` with `V1 only`. All three use
conditional 4's events: copy `10.18` (approach) and `10.19` (clear) into Variable 1 of 5 and 6.

| | Trigger | Action when True | Action when False | Delay | Actions |
|---|---|---|---|---|---|
| 4 | On Variable Change | Send then Exit Group | **Send then Exit Group** | 3 Seconds | 1: Immediate if True (lights on, `10.1C`). 2: Delayed if True (gate down, `10.1D`). 3: Immediate if False (gate up, `10.1E`) |
| 5 | On Variable Change | Send then Exit Group | **Send then Exit Group** | 4 Seconds | 1: Delayed if False (lights off, `10.24`) |
| 6 | On Matching Event | as it is | as it is (Evaluate Next) | 30 Seconds, Retriggerable `Yes` | 1: Delayed if True, with event `10.19` |

Action when False starts as "Evaluate Next", which sends nothing. If `10.1E` and `10.24` never come, it is
still that on conditional 4 or 5.

| Do | The node sends |
|---|---|
| `10.18`, then `10.19` after 10 s | `10.1C` at 0 s, `10.1D` at 3 s, `10.1E` at 10 s, `10.24` at 14 s |
| `10.18` and nothing more | `10.1C` at 0 s, `10.1D` at 3 s, `10.19` and `10.1E` at 30 s, `10.24` at 34 s |

**D. Power cut.** With the mast at yellow (send `10.01`, then `10.08`), wait 5 seconds and cut the power. At the next
start the node asks for its variables' events ("Identify Producers" in the monitor), and 3 seconds later
sends nothing, because nothing changed.

**E. The rest**
1. Hold Blue and Gold for 2 seconds at power-up: the defaults are back, and the node ID stays.
2. `W0`, then `W1`: the board resets within 3 seconds each time, and says which loop stopped.
3. Load the `.bin` over LCC with JMRI's Firmware Downloader.

---

## Building

Open the folder in the Arduino IDE with the
[arduino-pico](https://github.com/earlephilhower/arduino-pico) board package, not the Mbed one. Under **Tools**:
- Board: Raspberry Pi Pico 2
- Flash Size: **4MB (Sketch: 2MB, FS: 2MB)**. Firmware upgrade over LCC needs it, and the build stops
  without it.
- Optimize: Small

arduino-cli takes these from [`sketch.yaml`](sketch.yaml). New to all this? See
[`GETTING_STARTED.md`](../LCC_RPiPico_Common/GETTING_STARTED.md).

| Library | For |
|---|---|
| `ACAN2517` by Pierre Molinaro | CAN controller |
| `I2C_EEPROM` by Rob Tillaart | Settings chip |

OpenLcbCLib is included in `src/openlcb/` and `src/drivers/canbus/`, upstream `76957356`. Don't change it here
(Node Standard §10).

**Versions:** the SNIP software version is `"<standard revision>.<patch>"`, now **35.1**
(`NODE_SOFTWARE_VERSION_STR` in `openlcb_user_config.h`). `CDI.xml` must say the same.

### Tests on a PC

```
py -3 test/run_tests.py
```

It takes about two minutes and needs no board. It checks that copied and generated files are up to date, then
runs two sets of tests:
- [`test_logic_node.c`](test/test_logic_node.c): the logic around the engine, such as startup, saved states
  and power cuts in the middle of a save.
- [`test_firmware.cpp`](test/test_firmware.cpp): the whole firmware with the LCC library, on a simulated CAN bus,
  settings chip and clock. It logs in, is set up as JMRI would do it, and runs parts B to D of the bench test.

The engine's own tests are in `LCC_RPiPico_Common/logic_engine/test`.

---

## Firmware upgrade

The node takes a new image over LCC with JMRI's Firmware Downloader (Node Standard §10.1). Use the `.bin`, not
the `.uf2`. In the Arduino IDE, Sketch > Export Compiled Binary writes it to `build/`. The node refuses an image
for another product, board or chip, or one with a hole in it, and says why on the console. Settings, node
ID and saved states stay. The logic keeps running until the restart at the end.

---

## Serial console

115200 baud over USB, on the bench.

| Key | Action |
|---|---|
| `h` | Help |
| `s` | Status of the logic and of every conditional in use |
| `v` | Compare the settings on the chip with the ones in memory |
| `i` | All settings back to the defaults |
| `erase` | Everything on the chip to `0xFF`, then a restart that writes the defaults. Confirm with `Y` within 15 s |
| `clear` | Everything to `0x00`, then a restart. Confirm with `Y` |
| `p` | Log LCC messages, on or off |
| `m` | Log settings reads and writes, on or off |
| `f` | Firmware: this image's identity and CRC-32, and the upgrade's state |
| `w` | Watchdog: its state, and each loop's longest turn |
| `W0` / `W1` | Stop `loop()` / `loop1()` to test the watchdog |
| `N` | Give the node its ID: `N` and 12 hex digits, then `Y` |

None of these touches the node ID except `N`. The ID, the settings and the states are all on the settings chip.

---

## License

- **This project's own files** are under the BSD 2-Clause License, in [LICENSE](LICENSE).
- **Third-party code:** [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists every library in the
  firmware with its license. It and [licenses/](licenses/) go with every firmware image.
- The OpenLCB stack is Jim Kueneman's [OpenLcbCLib](https://github.com/JimKueneman/OpenLcbCLib),
  BSD-2-Clause.
