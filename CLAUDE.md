# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

This is a Raspberry Pi Pico project for driving small LCD displays, some with touchscreens. It has drivers for a handful of specific display modules (ST7796, ST7789V/ST7789Vi, ILI9341 and ILI9342C controllers), optionally paired with GT911/FT6336U touchscreen controllers, using the Pico SDK.

**Hardware Target:** the whole Raspberry Pi Pico family - everything here must build and run on both RP2040 (Pico, Pico W) and RP235x (Pico 2, Pico 2 W) boards. Don't assume RP2040-specific details (register layouts, address maps, peripheral quirks) hold on RP235x, or vice versa; prefer SDK-provided platform macros/functions over hand-rolled ones. See "Targeting a specific board" and "Platform Portability" below - a bug from exactly this kind of assumption (a hardcoded RP2040 XIP address-aliasing formula, wrong on RP235x) took a full debugging session to track down. Note that the hardware actually on the bench has changed between the two families, so the *checked-in default board is not necessarily the one you want* - see below.

**Key Components:**
- **Displays:** one driver class per display module (see "Display Drivers" below), all deriving from `Tft`. Controllers covered: ST7796 (320x480), ST7789V/ST7789Vi (240x320), ILI9341 (240x320), ILI9342C (320x240).
- **Panel interfaces:** 4-wire SPI (hardware SPI), 3-wire/9-bit SPI (PIO), and 8-bit 8080 parallel write-only (PIO). The interface is a separate object (`TftIf`) handed to the display driver, so any driver can in principle run over any interface its panel is wired for.
- **Touchscreen:** GT911 or FT6336U I2C touch controllers (only used with the ST7796 3.5" boards via `gui_test`).

## Build System

This project uses CMake with the Pico SDK build system.

### Building

```bash
# Initial setup (first time only)
mkdir -p build
cd build
cmake -G Ninja ..

# Build all targets, or one
ninja
ninja ili9342c_e26_test

# Or use the VS Code task
# "Compile Project" task runs: ninja -C build
```

### Build Outputs

Test/demo executables are built under `build/libraries/<lib>/test/`, e.g. `build/libraries/framebuffer/test/`, `build/libraries/gui/test/`, `build/libraries/touchscreen/test/`, `build/libraries/misc/test/`. Each executable generates:
- `.elf` - Executable with debug symbols
- `.uf2` - Firmware file for drag-and-drop programming
- `.bin`, `.hex` - Alternative firmware formats

### Flashing to Hardware

- **Drag-and-drop:** hold BOOTSEL while plugging in USB and copy the `.uf2` to the drive. This is the simplest way and doesn't depend on the debug probe or OpenOCD config.
- Via VS Code tasks (configured in `.vscode/tasks.json`):
  - **"Run Project"** - Uses picotool to load firmware via USB
  - **"Flash"** - Uses OpenOCD with a CMSIS-DAP debug probe
- The OpenOCD target file (`target/rp2040.cfg` vs `target/rp2350.cfg`) is chosen by the Raspberry Pi Pico VS Code extension from the CMake configuration. If OpenOCD says cores are "unavailable" / "Target not examined" while SWD DPIDR reads fine, first check that the board the project was built for matches the chip on the bench (see "Targeting a specific board").

## Architecture

### Library Structure

The project is organized into four git submodules under `libraries/`, plus top-level non-code material (`docs/`, `focus_lcd/`, `pico_complete_pinout.txt`):

1. **framebuffer** (`libraries/framebuffer/`)
   - `Framebuffer` (`framebuffer.h`) - abstract base: graphics primitives (lines, rectangles, circles incl. antialiased), text rendering with fonts, rotation (`Rotation::portrait/landscape/portrait2/landscape2`), `brightness()`.
   - `Tft` (`tft.h`, `src/tft.cpp`) - everything generic to a TFT controller: owns the DMA channel, its IRQ handler, the 64-slot async fill/copy operation queue, reset-pin handling, PWM backlight, windowing (CASET/RASET/RAMWR), and the pixel/line/rect/image/character drawing. A concrete display driver supplies only `init()` (its vendor power-on sequence) and `madctl()` (its rotation-to-MADCTL-byte mapping).
   - `TftIf` (`tft_if.h`) - abstract panel I/O: "write this command/data byte", "write 16-bit pixels", and "here is the FIFO address and DREQ to DMA a burst into". Implementations: `TftSpi4If`, `TftSpi3If`, `TftPar8If` (below).
   - One concrete class per display module (see "Display Drivers").
   - `*_cmd.h` command-opcode tables: `st7796_cmd.h`, `st7789_cmd.h`, `ili9341_cmd.h`, `ili9342c_cmd.h`. Opcodes with the same address can mean different things on different chips (e.g. `0xb7` is `GCTRL` on ST7789 but `EM` on ST7796), so don't reuse one table for another chip; the ILI9342C has its own table rather than reusing `ili9341_cmd.h`.
   - Fonts (`fonts/framebuffer/roboto_*.h`), color (`Pixel565`, `Color`), pixel images.

2. **gui** (`libraries/gui/`)
   - UI widget framework built on `Framebuffer`: `gui_widget.h`, `gui_button.h`, `gui_label.h`, `gui_slider.h`, `gui_number.h`, `gui_page.h`, `gui_macros.h`.
   - Its test (`gui_test`) uses `Ws35` + `Gt911`.

3. **touchscreen** (`libraries/touchscreen/`)
   - Abstract `Touchscreen`, drivers `Gt911` and `Ft6336u` (I2C), multi-touch (up to 5 points), same rotation system as `Framebuffer`.
   - Touchscreen rotation must match display rotation.

4. **misc** (`libraries/misc/`)
   - General utilities, headers under the namespaced `misc/*.h` include path (e.g. `#include "misc/argv.h"`).
   - `sys_led.h`, `dma_extra.h` (DMA interrupt multiplexer: lets multiple DMA channels share an IRQ; used by `Tft`), `spi_extra.h`, `i2c_extra.h`, `i2c_dev.h`, `pwm_extra.h`, `gpio_extra.h`, `util.h` (see "Platform Portability"), and others (`buf_log`, `dump`, `argv`, `args`, `str_ops`, `pretty_io`, `dbg_gpio`, `ibus`, `ring`, `rgb`, `timer`, `timer_extra`, `stdio_extra`, `tokens`).
   - Also `pwm_measure/` (a small standalone program) and `test_native/` (host-side tests).

### Display Drivers

All derive from `Tft` and take a `TftIf &` plus reset and backlight GPIOs. Constructors only store parameters, so a driver (and its `TftIf`) is safe to construct as a static/global; the real hardware setup happens in `init()`, which every driver's own `init()` must start by calling (`Tft::init()` - it has a body despite being pure virtual).

| Class | Panel / controller | Size (portrait) | Interface used in the test | Status |
|---|---|---|---|---|
| `Ws35` | Waveshare 3.5", ST7796 | 320x480 (ctor args) | 4-wire SPI | In use (also by `gui_test`) |
| `Hy35` | Hosyond 3.5", ST7796 | 320x480 (ctor args) | 4-wire SPI | Has a test program |
| `Ws24` | Waveshare 2.4" module, ILI9341 | 240x320 (ctor args) | 4-wire SPI | Has a test program; sends an 18-bit color map (RGBSET) |
| `NhdCfBsxv` | Newhaven NHD-2.4-240320CF-BSXV#-F, ST7789Vi | 240x320 (fixed) | 4-wire SPI **mode 3**, or 3-wire | Confirmed on hardware, both interfaces |
| `NhdAfCxxx` | Newhaven NHD-2.4-240320AF-CTXP and -CSXP, ST7789Vi | 240x320 (fixed) | 3-wire only | Confirmed on hardware (both parts use identical code) |
| `Fd24` | 4D Systems 4DLCD-24320240-IPS, ST7789V (older batch) | 240x320 (fixed) | 4-wire SPI **mode 3** | Init transcribed from vendor; not otherwise validated. A newer batch of this product uses ILI9341V and would need its own driver |
| `Ili9342c` | Focus LCDs E26RE-RW300-N and E23GA-CW320-N, ILI9342C | 240x320 (ctor args; see below) | 8-bit parallel | Bring-up in progress; see "ILI9342C" |

Notes:
- ST7789V is not ST7789Vi: despite the name, its vendor init uses different power/gamma tuning and two extra registers (RAMCTRL, RGBCTRL), and it needs INVON where the Newhaven parts don't. `Fd24` uses `St7789Cmd`, which covers both chips (ST7789Vi's command set is a superset of ST7789V's - see the comment at the top of `st7789_cmd.h`).
- `NhdCfBsxv`/`NhdAfCxxx`/`Fd24` hard-code their 240x320 size; the others take width/height as constructor args (which is the panel's *portrait* shape).
- SPI mode is a property of the `TftIf` (`TftSpi4If`'s `cpol`/`cpha` constructor args), not of the display class. The caller is responsible for constructing `TftSpi4If` with `SPI_CPOL_1`/`SPI_CPHA_1` for the mode-3 parts. `TftSpi3If`'s mode is fixed inside `spi3.pio`.
- Each driver's `init()` is a table of `wr_cmd | OPCODE, data...` / `wr_delay_ms | ms` entries run by `Tft::write_cmds()`. Newhaven `init()` is transcribed from Newhaven's sample code; `Fd24` from 4D Systems' datasheet page; `Ili9342c` from Focus LCDs' sample (`focus_lcd/sample.cpp`).
- Only some rotations of some drivers have been confirmed on real hardware; where that's the case it is stated in the driver's comments (e.g. `NhdAfCxxx::madctl()` deliberately differs from Newhaven's sample code, which does not give a useful rotation). If a non-default rotation comes out mirrored or flipped, adjust the MX/MY/MV bits in that driver's `madctl()`.

### Panel Interfaces (`TftIf`)

- **`TftSpi4If`** (`tft_spi4_if.h/.cpp`) - Pico SDK hardware SPI (MISO/MOSI/CLK/CS) plus a D/C GPIO. Optional `cpol`/`cpha`.
- **`TftSpi3If`** (`tft_spi3_if.h/.cpp`, `spi3.pio`) - 3-wire, 9-bit SPI: D/C is sent in-band as a ninth bit; PIO state machine; CS is a GPIO managed per transaction. `spi3_test` is a standalone PIO-level test (no display).
- **`TftPar8If`** (`tft_par8_if.h/.cpp`, `par8.pio`) - 8-bit 8080-style parallel, **write only** (RDX is just held high). D[7:0] must be eight *consecutive* GPIOs with D0 lowest; WRX is the PIO side-set pin; CSX and D/CX are plain GPIOs. Each byte is 3 PIO cycles (`byte rate = sm clock / 3`); the byte rate is a constructor argument and `freq()` reports the achieved rate. Two autopull modes: 8-bit (one byte per FIFO word) for commands/parameters, 16-bit (one big-endian pixel per FIFO word, high byte first) for pixel bursts. It relies on the DMA's 16-bit write being replicated into both halves of the 32-bit FIFO entry, same as `spi3.pio` (not yet confirmed on RP235x).

`TftPar8If` can also **read** (`TftIf::read_reg()`, exposed as `Framebuffer::read_reg()`): it briefly takes D[7:0] and WRX from the PIO, bit-bangs the command and the RDX read cycles, and gives the pins back. It needs RDX wired (`rd_pin`) and must not be used from an interrupt or during a DMA burst (`Tft::read_reg()` waits for idle first). `fb_tests.h` uses it to read the controller's power mode (`RDDPM`, 0Ah) after every test and warns if the panel is in sleep-in or display-off; the `panel_status` test also dumps the ID registers, and the `bp_*` tests report the panel state after you stop them. The SPI interfaces can't read (`read_reg()` returns false).

All three present 16-bit pixel DMA to the same `Tft` code, so `Tft` doesn't care which is in use.

### ILI9342C

`Ili9342c` (`ili9342c.h`, `src/ili9342c.cpp`, `ili9342c_cmd.h`) drives the Focus LCDs E26RE-RW300-N (2.6") and E23GA-CW320-N (2.3"); the datasheets are in `docs/` (`ILI9342C.pdf`, `ILI9342.pdf` for the related non-C part, `ILI9341.pdf`, `E26RE-RW300-N_Spec.pdf`, `E23GA-CW320-N_Spec.pdf`).

- It is close to ILI9341 (many DCS commands and vendor registers are shared) but **not a drop-in**: the panel is 320x240 *landscape-native* (unrotated is landscape), it needs `EXTC` (`0xC8` = `FF 93 42`) to unlock several registers, and `B6h` has `SS`/`GS` bits set in the vendor sequence that flip scan direction in both axes. Hence its own driver and command table.
- To keep the project convention that `Framebuffer`'s constructor takes the *portrait* shape (`width <= height`), construct with `(240, 320)`; this gives `landscape` as the native (MV=0) state. Only `Rotation::landscape` (MADCTL `0x08`, the vendor's value) is confirmed; the other three are derived and marked unverified in `madctl()`.
- `init()` is the vendor's sample, same order. The E23 has no vendor sample here; it currently runs the E26 init and is untested. Its viewing direction differs (6:00 vs 12:00) so it may need a different rotation.
- Interface: both modules run 8-bit 8080 parallel via `TftPar8If`. For ILI9342C, `IM[3:0] = 0100` is 8080-I 8-bit using D[7:0] (matches the wiring). `IM = 0000` would be 8080-II, which puts 8-bit data on D[17:10] instead - the E26 spec's own IM table is ambiguous about this, so check it first if the screen stays blank.
- Timing from the datasheet: write cycle >= 66 ns, WRX low/high pulses >= 15 ns each (roughly 15 MHz bytes max). In practice, with flying leads, **10 MHz bytes was unreliable and 1 MHz works much better**; `ili9342c_e26_test` is set to 1 MHz (`byte_hz_request`), but `ili9342c_e23_test` is still at 10 MHz (untested; lower it if the E23 misbehaves).
- Symptoms seen during bring-up: a white screen that never changes while the firmware keeps running means the controller has been reset or put to sleep/display-off (a glitch on RES or a stray command). Mitigations are electrical (pull-up + 100 nF on RES, pull-up on CSX, solid ground, short leads, series resistors, decoupling at the module).
- Backlight: LEDA to 5 V, four LEDK through resistors to a 2N3904 low-side switch driven by the backlight GPIO (active high, 1 = on) - this is the PWM-controlled `bk_pin`. E26 backlight is 4 chips, typical 80 mA total (min 70 mA); 82 ohm per LED gives about 80 mA, 150 ohm about 44 mA (dimmer). E23 is 60 mA total, so 150 ohm per LED is right.

### Test Programs

One executable per board/model rather than compile-time editing, all sharing `libraries/framebuffer/test/fb_tests.h` for the actual test/demo suite (an interactive menu on USB serial: enter a test number at the `>` prompt). `fb_tests.h` is `#include`d by each test's `main()` file, not compiled separately. Tests in the table run `reinit_screen()` (set landscape, clear to black) first unless the table entry sets `keep_screen` (the `backlight_NN` tests do, so they change only the backlight). The last menu entry, `run_all`, cycles through every test forever with a 2 s pause between tests (skipping the backlight tests); tests that otherwise run until a key press (`print_string_4`, `ImgButton`) are cut off after 10 s in that mode, and any key press stops the whole cycle. Tests should use `stop_requested()` instead of polling the keyboard themselves, and `test_sleep_ms()` for deliberate pauses, so `run_all` stays responsive.

Framebuffer tests (`build/libraries/framebuffer/test/`):
- `ws35_test`, `hy35_test`, `ws24_test`
- `nhd_cf_bsxv_test` (4-wire SPI mode 3), `nhd_cf_bsxv_3wire_test` (same panel over `TftSpi3If`), `nhd_af_cxxx_test` (covers both AF-CTXP and AF-CSXP)
- `fd24_test`
- `ili9342c_e26_test`, `ili9342c_e23_test`
- `spi3_test` (PIO 3-wire transport only, no display)

Other:
- `build/libraries/gui/test/gui_test.uf2` - GUI widget test (Ws35 + Gt911)
- `build/libraries/touchscreen/test/gt911_test.uf2`, `ft6336u_test.uf2`
- `build/libraries/misc/test/*.uf2` - `argv_test`, `args_test`, `argv_demo`, `i2c_dev_test`, `ibus_test`, `misc_test` (and `misc/pwm_measure`)

### Pin Configuration

There is no runtime pin configuration. Each test hard-codes its GPIOs in checked-in code; edit it to match your wiring and rebuild. Where the pins live varies:
- Constants at the top of the test's own `.cpp`: `ws35_test`, `hy35_test`, `nhd_*_test`, `fd24_test`.
- A small config header next to the test: `ws24_test_cfg.h`, `ili9342c_e26_cfg.h`, `ili9342c_e23_cfg.h` (the E23 one is a copy of the E26 pins with a TODO - the real E23 wiring differs).
- `libraries/gui/test/fb_gpio_cfg.h`/`ts_gpio_cfg.h` and `libraries/touchscreen/test/ts_gpio_cfg.h` for the GUI/touchscreen tests.

Typical ST7796 (Ws35, `gui_test`) wiring: SPI0 MISO 4, CS 5, SCK 6, MOSI 7, CD 8, RST 9, LED 12; GT911 on I2C0 SDA 20/SCL 21, address 0x14 or 0x5d, 400 kHz. Typical `ili9342c_e26_test` wiring: RDX 1, WRX 2, D/CX 3, CSX 4, RST 5, D0..D7 = GPIO 6..13, backlight (PWM) GPIO 15. `pico_complete_pinout.txt` in the repo root is a full Pico pinout reference.

### Display Coordinate System

All display drivers (and `Gt911`, on touchscreen-capable boards) use the same rotation system, defined by `Framebuffer::Rotation`/`Touchscreen::Rotation`:
- The constructor's width/height (or the fixed compile-time size, for `NhdCfBsxv`/`NhdAfCxxx`/`Fd24`) is the panel's *portrait* shape (width <= height) - the default/no-rotation state; `Framebuffer`'s constructor asserts it. The one exception to "unrotated == physical panel" is `Ili9342c`, whose silicon is landscape-native; see above for how that's handled.
- `set_rotation()` updates `width()`/`height()` and reprograms the controller's MADCTL register (`Tft::set_rotation()` waits for pending DMA first). Landscape use (the common case) is a rotation away: call `set_rotation(Rotation::landscape)` (or `landscape2`) after `init()`.
- `Tft::madctl()` (see the comment in `tft.h`) documents the MY/MX/MV/RGB bits and the convention: in portrait the cable is at the bottom, in landscape on the right; `portrait2`/`landscape2` are the 180-degree flips. `libraries/framebuffer/src/st7796_notes.txt` has a worked table of ST7796 MADCTL combinations.
- Origin (0,0) placement varies with rotation. Touchscreen rotation must match display rotation.

### DMA Architecture

Shared by every display via `Tft`:
- Single DMA channel allocated per driver instance, claimed in `Tft::init()`; transfers are 16-bit to the `TftIf`'s FIFO address, paced by its DREQ.
- Custom DMA IRQ multiplexer (`misc/dma_extra.c`) allows multiple handlers per IRQ; `Tft` registers via `dmax_irqn_set_channel_handler()`.
- Asynchronous operation queue (64 slots) for fill/copy operations. Operations execute in the background (the next one is started from the DMA IRQ handler); `wait_idle()` synchronizes. Anything that touches the panel directly from the main thread (pixel, print, set_rotation) calls `wait_idle()` first.
- Copy operations DMA pixel data directly from flash (XIP) when the source is there, using `misc/util.h`'s `xip_nocache()` to bypass the cache - see "Platform Portability" below for a bug this hit.
- Nothing may wait forever. `Tft::wait_idle()` and the op-queue-full wait go through `Tft::wait_progress()`, which gives up (and calls `Tft::recover()`: abort DMA, empty the queue, `TftIf::recover()`) if neither the queue head nor the DMA's remaining count moves for 500 ms. `TftPar8If`'s own waits (which run in the DMA interrupt handler) are bounded to 20 ms and counted. `Framebuffer::errors()` reports the total and `fb_tests.h` prints a warning after any test that triggered one. `TftSpi3If` and `TftSpi4If` do not yet bound their waits.
- Character printing (`Tft::print()`) is the exception: it fills a small working buffer (supplied to the constructor as `work`/`work_bytes`) and writes it with the *blocking* `TftIf::write_data16_blocking()` rather than DMA.

### Backlight

`Tft`'s `bk_pin` (pass -1 for "no control; assume always on") is driven with 5 kHz PWM, 8-bit duty, active high; `brightness(0..100)` sets the duty (100 is a steady high with no switching). It stays at 0 until something calls `brightness()`, so the screen starts dark. PWM reconfigures the whole PWM slice (wrap/clkdiv are shared by both channels), so don't also drive PWM on the slice-mate pin.

### Code Style

The project uses a custom clang-format configuration (`.clang-format`):
- Based on Google style
- 4-space indentation
- No short blocks/functions/loops on single lines
- Braces after classes and functions on new lines
- Pointer alignment to the right (`int *ptr`)

## Common Development Tasks

### Working with Submodules

The four libraries are git submodules (`.gitmodules`, GitHub `jdfin/pico_libraries_*`). A change under `libraries/<lib>/` is committed *in the submodule first*, then the superproject commit records the new submodule pointer:

```bash
git submodule update --init --recursive      # first time

cd libraries/framebuffer
git add ... && git commit                    # commit inside the submodule
cd ../..
git add libraries/framebuffer                # record the new pointer
git commit -m "update framebuffer submodule"
```

### Adding New Graphics Features

When extending the framebuffer library:
1. Add virtual methods to `Framebuffer` if needed by multiple drivers.
2. Implement the generic logic once in `Tft` (shared by every display) rather than duplicating it per driver; only chip/panel-specific pieces (`init()`, `madctl()`) belong in a concrete subclass.
3. Consider DMA implications - large transfers should use async operations.
4. Update `fb_tests.h` (shared by every display's test executable) to demonstrate new features.

### Adding a New Display

- Write a new `Tft` subclass: its own `init()` (table of `wr_cmd | ...` entries from the vendor's sample) and `madctl()`, using a similar existing driver as the template. If the chip's opcodes differ from the existing `*_cmd.h` tables in meaning, add a new command table instead of reusing one. Only confirmed MADCTL values should be described as confirmed; mark derived ones unverified.
- Pick (or add) a `TftIf` for how the panel is wired; a new bus is a new `TftIf` subclass (see `TftPar8If` as the most recent example: a PIO program plus a `TftIf` over it).
- Add one test executable per board/model (a small `*_test.cpp` that constructs the `TftIf` and driver and includes `fb_tests.h`), plus CMake entries in `libraries/framebuffer/CMakeLists.txt` and `test/CMakeLists.txt`. Prefer this over compile-time switches so nothing needs source editing to target a specific display. Put the wiring in the test's own `.cpp` or a small cfg header.
- Data sheets for the controllers and modules go in `docs/`; vendor sample code that an `init()` was derived from goes in a clearly named top-level directory (e.g. `focus_lcd/`) and is referenced in the driver's comments.

### Debug Output

All executables use USB serial for stdio:
- `pico_enable_stdio_uart(target 0)` - UART disabled
- `pico_enable_stdio_usb(target 1)` - USB enabled
- `main()` waits for `stdio_usb_connected()` (blinking the LED via `SysLed`) before proceeding
- Use `printf()` for debug output

### Compiler Flags

All targets compile with strict warnings:
```cmake
add_compile_options(-Wall -Wextra -Werror)
```

Warnings are treated as errors. Fix all warnings before committing. (This includes `-Wmissing-field-initializers`: aggregate struct tables need explicit values or default member initializers.)

## SDK Configuration

- **Pico SDK Version:** 2.2.0 (set in CMakeLists.txt)
- **Toolchain:** arm-none-eabi-gcc 14_2_Rel1
- **Board:** `PICO_BOARD` is a plain CMake cache variable set near the top of `CMakeLists.txt` (`set(PICO_BOARD ... CACHE STRING ...)`); the checked-in default is currently `pico` (RP2040). `PICO_PLATFORM` (`rp2040` vs `rp2350-arm-s`) is derived automatically from it by the Pico SDK.
- **Standards:** C11, C++17

### Targeting a specific board

Everything here is expected to build for any RP2040 or RP235x board (see "Hardware Target" above). To switch targets, either edit the `set(PICO_BOARD ...)` line in `CMakeLists.txt` or pass `-DPICO_BOARD=<board>` when configuring (e.g. `pico`, `pico_w`, `pico2`, `pico2_w`), then do a clean reconfigure (`rm -rf build && mkdir build && cd build && cmake -G Ninja ..` - a `CACHE` variable and the derived `PICO_PLATFORM` from a stale `build/` won't pick up the change on their own). A firmware/board mismatch (an RP2350 build flashed to an RP2040, or the reverse) fails in confusing ways, and with OpenOCD shows up as cores that can't be examined; the UF2's family ID (the last word of the first 32-byte block) tells you which it is: `0xe48bff56` is RP2040; an RP2350 build has a different ID (an RP2350 `pico2_w` build here showed `0xe48bff57`).

### Platform Portability

RP2040 and RP235x differ in low-level details (register layouts, address maps, peripheral quirks) that aren't always obvious from the code. A concrete example hit in this project: `misc/include/misc/util.h`'s `xip_nocache()` computed the DMA-safe (cache-bypassing) XIP address with a hardcoded bit-pattern trick (`(addr & ~0x0f000000) | 0x03000000`) that's only correct on RP2040, where `XIP_NOCACHE_NOALLOC_BASE` happens to be `XIP_BASE + 0x03000000`. On RP235x that offset is `0x04000000`, so the same formula pointed every flash-sourced DMA transfer at an unrelated address - silently reading garbage (which rendered as black, indistinguishable from an already-cleared screen) or hanging outright. Fixed by computing the offset from `XIP_BASE` and reapplying it to the SDK's own `XIP_NOCACHE_NOALLOC_BASE`, correct on both platforms.

When touching low-level/DMA/XIP/PIO/memory-map code, prefer the SDK's own named constants and functions (`XIP_BASE`, `XIP_NOCACHE_NOALLOC_BASE`, etc.) over reconstructing addresses or bit patterns by hand, and if a fix or workaround is only verified on one platform, say so in a comment. (Examples of currently RP2040-only-verified assumptions: the DMA 16-bit-write replication that `spi3.pio`/`par8.pio` depend on.)

## Repository Contents Outside `libraries/`

- `docs/` - controller and module datasheets (ST7789V, ST7789VI, ST7796S, ILI9341, ILI9342, ILI9342C, and the Focus LCDs E23GA-CW320-N / E26RE-RW300-N module specs).
- `focus_lcd/sample.cpp` - the Focus LCDs vendor sample (originally not buildable), minimally edited to build with the Pico SDK; it is where `Ili9342c::init()` comes from. It runs but doesn't visibly do anything on its own.
- `pico_complete_pinout.txt` - Pico pinout reference.
- `arduino/` - removed from the working tree (still in git history): Arduino reference sketches (4D Systems and Newhaven vendor code) that `Fd24`/`Nhd*::init()` were derived from.
- `.vscode/` - tasks (Compile/Run/Flash/Rescue Reset), launch config (Cortex-Debug with OpenOCD), kits.
