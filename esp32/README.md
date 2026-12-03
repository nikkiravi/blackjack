# esp32/ — the blackjack gadget

The Arduino sketch for the desk gadget: an ESP32 drives a 2.8" screen, four buttons and a knob, and plays
the same game as `make play`. All the blackjack rules come from `../core/`, unchanged. This folder only
holds the "glue": drawing on the screen, reading input, and saving the bankroll.

## Parts

| Part | Notes |
|---|---|
| ESP32 DevKit, 30-pin (ESP-WROOM-32) | USB chip CP210x; shows up as `/dev/ttyUSB0` |
| 2.8" SPI TFT, ILI9341, 240×320 (red board) | touch and SD-card pins unused |
| KY-040 rotary encoder | bet up/down, press = deal |
| 4 × 12 mm push buttons | Hit, Stand, Double, Split |
| breadboards, male-to-female and male-to-male jumper wires | |

## Wiring

Unplug the USB before changing any wire.

### Screen

Screen pins are listed left to right as printed on the module.

| Screen pin | ESP32 pin | Why |
|---|---|---|
| VCC | 3V3 | power (3.3 V, never 5 V) |
| GND | GND | ground |
| CS | D5 | chip select (the ESP32's standard SPI CS pin) |
| RESET | D4 | screen reset |
| DC | RX2 (GPIO 16) | command vs. pixel data |
| SDI (MOSI) | D23 | data to the screen (hardware SPI) |
| SCK | D18 | SPI clock (hardware SPI) |
| LED | D22 | backlight, so the program can switch it off |
| SDO (MISO), T_* pins | not connected | D19 is still reserved for MISO in the screen setup |

### Buttons

Each button has one leg on its GPIO pin and the other on GND. No resistors: the sketch turns on the
ESP32's internal pull-ups, so a pin reads HIGH when released and LOW when pressed.

| Button | ESP32 pin |
|---|---|
| Hit (green) | D26 |
| Stand (red) | D25 |
| Double (yellow) | D33 |
| Split (blue) | D32 |

### Knob (KY-040)

| Knob pin | ESP32 pin |
|---|---|
| CLK | D27 |
| DT | D14 |
| SW (press) | D13 |
| + | 3V3 (never VIN, which is 5 V) |
| GND | GND |

Pins avoided on purpose: TX0/RX0 (USB uploads), D0/D2/D12/D15 (boot "strapping" pins), D34–D39 (input only,
no internal pull-ups).

## How to play

| Control | Does |
|---|---|
| Turn the knob | bet up / down ($2 steps) |
| Press the knob | deal; next round after a result; fresh bankroll when broke |
| Green / red / yellow / blue | hit / stand / double / split |

- **Table rules:** 6 decks, reshuffled at 75%; the dealer stands on all 17s; blackjack pays 3:2; double on any
  first two cards (also after a split); split once, and split aces get one card each.
- **Money:** start with $200, bets from $2 to $1000. Drop below $2 and the next knob press shows
  "Bankrupt!"; press again for a fresh $200.
- **Illegal moves** (say, Split on a non-pair) show a short red message instead of doing nothing.
- **The bankroll is saved** in the ESP32's flash (Preferences, namespace `blackjack`) whenever it changes,
  so it survives unplugging, even mid-hand.

## Setting up the Arduino side (one time)

1. **Arduino IDE 2.x.** On Ubuntu it must be started with `--no-sandbox`:
   ```
   ~/Downloads/arduino-ide_2.3.10_Linux_64bit.AppImage --no-sandbox
   ```
2. **Allow USB serial access** (then log out and back in): `sudo usermod -aG dialout $USER`
3. **ESP32 board support:** Boards Manager → "esp32" by Espressif (tested with 3.3.12). Board: **ESP32 Dev Module**.
4. **Screen library:** Library Manager → **TFT_eSPI** (tested with 2.5.43). Then give it this gadget's pins:
   ```
   cp esp32/TFT_eSPI_User_Setup.h ~/Arduino/libraries/TFT_eSPI/User_Setup.h
   ```
5. **Let the Arduino build see `core/`:** link it into the Arduino libraries folder (one copy, shared with
   the PC tests):
   ```
   ln -s ~/Documents/blackjack/core ~/Arduino/libraries/blackjack_core
   ```
6. Open `esp32/esp32.ino`, pick the board and port, and press Upload.

**Without the IDE:** with the IDE closed, `arduino-cli` does the same build and upload from the repo root:
```
arduino-cli compile --upload -p /dev/ttyUSB0 --fqbn esp32:esp32:esp32 \
  --config-file ~/.arduinoIDE/arduino-cli.yaml esp32
```

## Serial keys (debugging)

The game also takes keys from the Serial Monitor at **115200** baud:

| Key | Does |
|---|---|
| `+` / `-` | bet up / down |
| `n` | deal / next round (stands in for the knob press; the monitor sends a newline after every line) |
| `h` `s` `d` `p` | hit, stand, double, split |

## Troubleshooting

- **The screen is white:** the screen library lost its settings. Redo step 4.
- **The screen goes dark right after rewiring:** usually a short, such as a wire in the + rail that belongs in −.
  Unplug and check the last wires you moved.
- **A button or the knob does nothing:** long breadboards often split their power rails in the middle, so
  half the rail is dead. Keep the GND wires on the same half as the ESP32's GND.
- **Upload stuck on "Connecting…":** hold the board's **BOOT** button until the percentages start.
- **The board is silent after a script opened the serial port:** some serial tools reset it into download mode.
  Press **EN** (reset). In pyserial, set `dtr = False` and `rts = False` before `open()`.
- **The IDE becomes very slow:** usually a `Serial.print` in `loop()` with no delay, flooding the Serial Monitor.
  Only print or draw when something changes.
- **Start over at $200:** go broke, or upload once with Tools → **Erase All Flash Before Sketch Upload:
  Enabled** (this wipes the saved bankroll).
