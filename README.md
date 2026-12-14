# LCC_RPiPico_Logic

An OpenLCB (LCC) node that holds a layout's logic. It listens to events on the LCC bus and answers
with other events: a signal aspect from block detectors, a crossing gate from an approach detector,
a route from one button. It uses the conditionals that Tower LCC and Signal LCC users already know,
64 of them in one node, or 128 with a 64 KB settings chip, set up from JMRI.

**Status (2026-12-14):** the whole [Bench test](#bench-test) has passed. Parts A to E passed on one board on
2026-12-13: a signal mast and a crossing gate set up and run from JMRI, their states after a power cut, the
buttons, the watchdog and the upgrade over LCC. On 2026-12-14 the 64 KB build ran on a v2.95 board with a
24LC512: a layout's 120 conditionals, gathered by the converter from its nodes' JMRI backups, were
restored onto it and read back, and parts F and G passed, the lines and a fast clock. Still to
come in phase L3: test 27, a Signal LCC-32H on both ends of a track circuit, and the conditionals on the layout.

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

- **64 conditionals, or 128** with a 64 KB settings chip ([below](#a-64-kb-settings-chip)). Each has two variables
  set by events, a function that combines them, a delay and four actions that send events. Consecutive
  conditionals can form a group, such as a signal mast.
- **Track circuits** that work with Signal LCC nodes: 32 received, or 64 with a 64 KB chip, and eight sent.
- **16 lines** on the board's IO1 and IO2 connectors, each an input or an output with its own On and Off
  events. Inputs are debounced; outputs can hold or pulse.
- **Clock times:** spans of time on an LCC fast clock, such as 22:00 until 06:00.
- **A variable can also watch** a line, a clock time, another conditional, or the end of startup.
- **Conditionals from Tower LCC and Signal LCC-32H nodes** can be moved here from JMRI backups, with a tool that
  translates them ([below](#moving-conditionals-from-tower-lcc-and-signal-lcc-32h-nodes)).
- **States survive a power cut,** and at startup the node asks the layout what changed meanwhile.
- **Live status in JMRI:** every variable, result and running delay.
- **Event loops are stopped** instead of flooding the bus, and the status page names the conditional.

**Not yet:** track circuits tried with a real Signal LCC-32H (phase L3). Masts on NeoPixel strings come in phase L4.

---

## Hardware

A v3.0 Node board with a Pico 2, or a v2.95 one. No breakout board. [`ProjectConfig.h`](ProjectConfig.h) picks
the board: the two differ only in pin 10 of IO2 and in the buttons.

| Part | Details |
|---|---|
| CAN controller | MCP2517/2518FD on SPI0 (gp0–4) |
| Settings chip | 24LC256 (32 KB), or 24LC512 (64 KB) for 128 conditionals; on I2C1 (gp6/7), address `0x50`, at 400 kHz |
| Lines 1–8 | IO1 pins 1–4 and 7–10 (gp8–15). Pin 5 is ground, pin 6 the jumper-selected 3.3 V or 5 V |
| Lines 9–16 | IO2 pins 1–4 and 7–10: gp16–22, then gp5 on v3.0 or gp26 on v2.95 (also IO3 pin 1) |
| Blue and Gold buttons, v3.0 | gp5 and gp28: factory reset, held together at power-up. Line 16 shares the Blue button's pin |
| Blue and Gold buttons, v2.95 | gp21 and gp22, the pins of lines 14 and 15. No factory reset there: two inputs on those lines that read low at power-up, such as two occupied blocks, would wipe the settings. Use the console's `erase` |

A button's line also lights the button's LED when it is a high output. Don't press the button of a line that
is an output: that shorts the output to ground.

The lines are 3.3 V Pico pins good for a few milliamps: an LED with a 1 kΩ resistor is fine, but relays,
lamps and motors need a driver board. Don't put 5 V on an input. An input set to "on when high" has no
pull-down, so whatever drives it must drive it both ways.

The node checks the settings chip at every start. If it doesn't answer or is smaller than the build expects,
the logic stays stopped, and the console and the status page say so.

### A 64 KB settings chip

A 24LC512 holds 128 conditionals and 64 received track circuits. Order the narrow package, Microchip's `/SN`.
To change a node over:

1. In JMRI, open the node's configuration and press **Backup...**.
2. Fit the 24LC512 in IC5.
3. In [`BoardSettings.h`](BoardSettings.h), put `//` in front of `#define I2C_DEVICESIZE 32768` and take it off
   `#define I2C_DEVICESIZE 65536`. On a v2.95 board, also swap the two board lines in
   [`ProjectConfig.h`](ProjectConfig.h). Build and upload over USB: an update over LCC refuses an image built
   for the other chip size.
4. Give the node its ID again with the `N` and `Y` serial commands: a new chip has none.
5. **Clear JMRI's CDI cache,** or JMRI shows the 32 KB layout and writes the track circuits to the wrong place.
6. Open the configuration, press **Restore...** and choose the file from step 1, then **Save Changes**. Every
   setting has the same name in both builds, so all of them are found. The event IDs stay the same.

The track circuits received are 1 to 8 with Sources 1 to 8, as on a Tower LCC. Any of them, up to 32 on a 32 KB chip
and 64 on a 64 KB one, can be watched with Source "The track circuit in Number" and its number in **Number**.

---

## Setting it up in JMRI

Open the node's configuration window. After a firmware update, clear JMRI's CDI cache first, or it may show
the old layout.

| Segment | Settings |
|---|---|
| Node | Name and description |
| Reset Control | "Clear everything back to factory defaults" does that at the next restart |
| Logic Settings | At Startup, Wait for Answers, and Clock: which LCC fast clock the clock times follow. Clock takes effect at the next restart |
| Track Circuits Received | For each one, the sending circuit's Stop event |
| Track Circuits Sent | Eight events for each circuit, to copy into actions |
| Clock Times | Eight spans of time, such as 22:00 until 06:00. Until is not included |
| Lines | For each of the 16: Function, Time (debounce or pulse, in 10 ms units), On and Off events |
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
| Variable 1 and 2 | True after one event, false after another. Or, with Source: a track circuit's speed, a line, another conditional, a clock time, or the end of startup. Trigger says whether a change, every event or nothing about this variable makes the conditional look again |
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

## Moving conditionals from Tower LCC and Signal LCC-32H nodes

[`tools/gather_conditionals.py`](tools/gather_conditionals.py) gathers the conditionals of RR-CirKits nodes into one
file to restore onto this node. It reads Tower LCC (software rev-C7e1) and Signal LCC-32H (rev-C1c). The 32H keeps
driving its masts: the conditionals here send it the same events its own conditionals did.

1. In JMRI, open each node's configuration and press **Backup...**. Put the files in one folder, such as
   `layout_configs` here, which git ignores. Back up the other nodes too: the tool uses them to check events.
2. Choose which nodes' conditionals to move, and run:
   ```
   py -3 tools/gather_conditionals.py layout_configs/config.02.01.57.00.03.07-*.txt --also layout_configs/config.*.txt
   ```
   The first files are converted, and those after `--also` are only read. It writes to `layout_configs/converted`.
   For a node with a [64 KB chip](#a-64-kb-settings-chip), add `--chip 64`. When things don't fit 32 KB but would
   fit 64 KB, the tool says so.
3. Read `report.md`: what went where, and **Events to check**, which lists events that the moved conditionals
   send or watch and no other node in the backups uses. That can be JMRI, or a mistake that was already there.
4. Open this node's configuration, press **Restore...**, choose `logic_node_restore.txt`, then **Save Changes**. It
   replaces **every** conditional and every received track circuit on this node.
5. Right away, do the same on each old node with its `block.<node ID>.<name>.txt`. It blocks the conditionals that
   moved, so that two nodes don't both act. To undo, restore that node's own backup.

Settings are translated by what they mean: the three kinds of node number some choices differently, such as "V1
Only" and "Last (Single)". The tool stops, and writes no restore file, for anything this node can't do the same
way: "AND with Next" or "OR with Next", an action that sends a track speed, a value it doesn't know, or more than
this node's 64 conditionals and 32 received track circuits (128 and 64 with `--chip 64`).

A few things are changed on the way, and the report says each time:
- Blocked conditionals are left out; groups stay together.
- A node's last group without a Last (Single) becomes Last here, so that the next node's group doesn't join it.
- A variable that its Logic Operation ignores, and that watches a track circuit, gets no events, so that it takes
  no track circuit.
- Track circuits that several nodes watch with the same Link become one.

---

## Bench test

Parts A to E passed on 2026-12-13, on one board. Parts F and G passed on 2026-12-14, on a v2.95 board with
a 24LC512 and the 64 KB build.

Use a bench bus with no layout on it: node, JMRI's adapter, and power. Event numbers below are the last
two bytes of the node's own event IDs, so `10.04` on node `05.01.01.01.94.22` means
`05.01.01.01.94.22.10.04`. They are the IDs each setting starts with.

In JMRI, send events with "Send Event Produced" in the window *Send CAN Frames and OpenLCB Messages*, and
watch them in the OpenLCB Monitor.

**A. First start**
1. Flash it over USB. At the first start it writes its defaults, also on a board that was another node
   before: **that board's settings are lost**, so save them from JMRI first if you need them.
2. Give it its node ID: `N` and its 12 hex digits on the console, as `N05.01.01.01.94.22` or `N050101019422`.
   Check the ID in the reply, then type `Y`. Use one that no other node has. A
   board that already had an ID keeps it. Giving it another one sets everything back to the defaults.
3. Type `v`. It must say `0 of 10240 bytes differ`, or `0 of 18432` with a 64 KB chip. Type it ten
   times. If it ever differs, set `I2C_CLOCK_HZ` to `100000` in [`BoardSettings.h`](BoardSettings.h) and
   note it: the pull-ups are then too weak for 400 kHz.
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
1. On a v3.0 board, hold Blue and Gold for 2 seconds at power-up: the defaults are back, and the node ID stays.
2. `W0`, then `W1`: the board resets within 3 seconds each time, and says which loop stopped.
3. Load the `.bin` over LCC with JMRI's Firmware Downloader.

**F. Lines.** Wire a push button from IO1 pin 1 to pin 5 (ground), and an LED with a 1 kΩ resistor from
each of IO1 pins 3 and 4 to pin 5. Clear JMRI's CDI cache first: this firmware adds the Lines segment. Set:
- Line 1: Function `Input, on when low (pull-up)`. Its events are `01.00` (on) and `01.01` (off)
- Line 3: Function `Output, high when on`. Events `01.04` and `01.05`
- Line 4: Function `Output, high when on`, Time `50` (half a second). Events `01.06` and `01.07`
- Conditional 7: Group Function `Last (Single)`, Variable 1 Source `A line is on`, Number `1`, Logic Function
  `V1 only`, Action when False `Send then Exit Group`, Action 1 `Immediate if True` with event `01.04`,
  Action 2 `Immediate if False` with event `01.05`

| Do | The node sends | The LEDs |
|---|---|---|
| Press the button | `01.00` and `01.04` | Line 3 on |
| Release it | `01.01` and `01.05` | Line 3 off |
| Send `01.06` | nothing | Line 4 on for half a second |
| Send `01.04`, wait 10 s, cut the power, power up | only its questions, as in part D | Line 3 on again as soon as the node starts |

Live Status shows each line's state.

**G. A fast clock.** Clock events are ordinary event reports, so JMRI's Send Event Produced can play the
clock: `01.01.00.00.01.00.HH.MM` reports the time HH:MM on the default fast clock, in hexadecimal. Set:
- Logic Settings, Clock: `Default fast clock`. Then restart the node
- Clock Times, Time 1: from 22 h 0 min until 6 h 0 min
- Conditional 8: Group Function `Last (Single)`, Variable 1 Source `A clock time`, Number `1`, Logic Function
  `V1 only`, Action when False `Send then Exit Group`, Action 1 `Immediate if True` (`10.3C`), Action 2
  `Immediate if False` (`10.3D`)

| Do | The node sends |
|---|---|
| Restart it | among its startup messages, `01.01.00.00.01.00.F0.00`: it asks the clock for the time |
| Wait 10 s, then send `01.01.00.00.01.00.17.00` (23:00) | `10.3C` |
| Send `01.01.00.00.01.00.06.00` (06:00) | `10.3D` |
| Send `01.01.00.00.01.00.05.3B` (05:59) | `10.3C`: the clock went back into the span |

Live Status shows the fast clock's hour and minute, and that clock time 1 is on or off. If you have a real
LCC fast clock, such as JMRI's, its time shows there too.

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

It takes about four minutes and needs no board. It checks that copied and generated files are up to date, then
runs three sets of tests. The first two run twice, built for a 32 KB and for a 64 KB chip:
- [`test_logic_node.c`](test/test_logic_node.c): the logic around the engine, such as startup, saved states
  and power cuts in the middle of a save.
- [`test_firmware.cpp`](test/test_firmware.cpp): the whole firmware with the LCC library, on a simulated CAN bus,
  settings chip, clock and pins. It logs in, is set up as JMRI would do it, runs parts B to D of the bench
  test, and tries lines and a fast clock.
- [`test_gather_conditionals.py`](test/test_gather_conditionals.py): the converter, on small backups of each kind.

The engine's own tests are in `LCC_RPiPico_Common/logic_engine/test`.

---

## Firmware upgrade

The node takes a new image over LCC with JMRI's Firmware Downloader (Node Standard §10.1). Use the `.bin`, not
the `.uf2`. In the Arduino IDE, Sketch > Export Compiled Binary writes it to `build/`. The node refuses an image
for another product, board or chip, or one with a hole in it, and says why on the console. Settings, node
ID and saved states stay. The logic keeps running until the restart at the end.

**From a build before 2026-12-14 on a 32 KB chip:** the settings moved, to make room for 32 track circuits
received instead of 8, so the node starts with its defaults. Press **Backup...** in JMRI first, and restore
that file after the upgrade: every setting keeps its name. The node ID stays. A 64 KB chip is unaffected.

---

## Serial console

115200 baud over USB, on the bench.

| Key | Action |
|---|---|
| `h` | Help |
| `s` | Status of the logic, the fast clock, the lines and every conditional in use |
| `v` | Compare the settings on the chip with the ones in memory |
| `i` | All settings back to the defaults |
| `erase` | Everything on the chip to `0xFF`, then a restart that writes the defaults. Confirm with `Y` within 15 s |
| `clear` | Everything to `0x00`, then a restart. Confirm with `Y` |
| `p` | Log LCC messages, on or off |
| `m` | Log settings reads and writes, on or off |
| `f` | Firmware: this image's identity and CRC-32, and the upgrade's state |
| `w` | Watchdog: its state, and each loop's longest turn |
| `W0` / `W1` | Stop `loop()` / `loop1()` to test the watchdog |
| `N` | Give the node its ID: `N` and 12 hex digits, with or without dots, then `Y` |

None of these touches the node ID except `N`. The ID, the settings and the states are all on the settings chip.

---

## License

- **This project's own files** are under the BSD 2-Clause License, in [LICENSE](LICENSE).
- **Third-party code:** [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists every library in the
  firmware with its license. It and [licenses/](licenses/) go with every firmware image.
- The OpenLCB stack is Jim Kueneman's [OpenLcbCLib](https://github.com/JimKueneman/OpenLcbCLib),
  BSD-2-Clause.
