# Project Overview

Air ride suspension controller for a 1964 Chevrolet Impala with WiFi mobile control.

### Features
- **Pressure Monitoring**: VDO 10-180 ohm sensors for tank and 4 air bags
- **Solenoid Control**: RideTech Big Red 4-way manifold (8 solenoids - inflate/deflate per corner)
- **Dual Compressors**: Smart pump control - both on below 70 PSI, alternating above
- **WiFi Control**: Mobile web interface with 3 presets (Lay, Cruise, Max)
- **Safety**: Tank cutoff, max/min pressure limits

### Hardware Components
- ESP32-S3 dev board
- 5x VDO 0-150 PSI pressure sensors (10-180 ohm resistance)
- 1x RideTech Big Red 4-Way Manifold (8 solenoids)
- 2x 12V air compressor pumps
- 10-channel relay module
- Air tank and plumbing

## Tech Stack

- **Platform**: ESP32-S3
- **Language**: C/C++ (Arduino)
- **Build**: PlatformIO
- **WiFi**: Built-in AP mode (SSID and password set in `include/secrets.h`)

## Project Structure

```
├── esp32-full/             # Current firmware (ESP32-S3)
│   ├── src/                # main.ino and the .cpp files
│   ├── include/            # Headers; config.h has the pins and limits
│   ├── html/               # React web UI
│   ├── docs/SCHEMATIC.txt
│   ├── test/               # Logic tests that run on a PC
│   ├── build.sh            # UI, C header, then firmware
│   └── flash.sh            # Upload over USB (macOS)
│
├── archive/                # Old versions, not maintained or built
│   ├── arduino-mega/
│   ├── esp32/
│   └── esp32-advanced/
│
├── scripts/                # Checks used by the automatic build
├── .github/workflows/      # build.yml compiles firmware and UI on every PR
└── CLAUDE.md
```

## Firmware Features (`esp32-full/`)

Make all changes here. Leave `archive/` alone.

- **Hold Buttons**: Press and hold +/- for continuous inflate/deflate
- **Target PSI Display**: Shows current and target pressure for each bag
- **Ride Height Memory**: Save/restore last position (EEPROM)
- **Level Mode**: Auto-match left/right pressures (Front, Rear, or All)
- **Watchdog Timer**: Auto-reset if system hangs
- **Solenoid Timeout**: 30-second max to prevent overheating
- **Pressure Smoothing**: ADC averaging for stable readings
- **OTA Updates**: Wireless firmware updates
- **Pump Runtime Tracking**: Maintenance scheduling
- **Tank Lockout**: Hysteresis prevents pump cycling

## Development Commands

```bash
cd esp32-full
pio run              # Build firmware
pio run -t upload    # Upload to board
pio run -e custom-board -t upload   # Same, for the custom circuit board (active-HIGH)
pio device monitor   # Serial monitor

./test/run.sh        # Leak and calibration logic tests, no board needed
./build.sh           # Rebuild UI, C header and firmware
```

After changing anything in `html/`, run `html/build_header.sh` and commit `include/html_content.h`. The automatic build fails if the two don't match.

## WiFi Control

- Copy `esp32-full/include/secrets.example.h` to `include/secrets.h` (ignored by git). The firmware won't compile without it.
- Set a unique AP SSID/password and a unique OTA password.
- Never commit `secrets.h` or print passwords over serial.
- **IP**: 192.168.4.1 (default AP IP)

### Presets
| Preset | Front PSI | Rear PSI |
|--------|-----------|----------|
| Lay    | 0         | 0        |
| Cruise | 80        | 50       |
| Max    | 100       | 80       |

## Code Style & Conventions

- Use `UPPER_CASE` for pin definitions and constants
- Use `camelCase` for functions and variables
- Group related pins together
- Comment hardware-specific values (PSI ranges, calibration values)

## Important Notes

- VDO sensors use voltage divider: 100Ω reference resistor to 3.3V
- Relays are active-LOW. The custom board is active-HIGH: use the `custom-board` environment, because the wrong build turns every valve and pump on at rest
- `esp32-full`: switch valve and pump pins only through `Outputs.h`, so demo mode can't energize hardware
- `esp32-full`: run `test/run.sh` (leak and calibration logic) and `test/host/run.sh` (output pins) after changing control logic, no ESP32 needed
- Firmware limits don't replace a tank relief valve and a hardwired pressure cutoff switch
- ESP32-S3: Use only ADC1 pins (GPIO 1-10) - ADC2 conflicts with WiFi
- RideTech Big Red solenoids use Weatherpak connectors
- Always test relay polarity before final installation
