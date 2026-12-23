# Impala Air Ride

Firmware and web controls for an air-ride suspension controller on an ESP32-S3.

## Repository layout

- `esp32-full/` — current firmware and web UI
- `archive/` — older Arduino Mega, basic ESP32 and advanced ESP32 versions, not maintained
- `scripts/` — checks used by the automatic build

## Configure credentials locally

The firmware needs a local credential header that git ignores:

```bash
cp esp32-full/include/secrets.example.h esp32-full/include/secrets.h
# Edit esp32-full/include/secrets.h and replace every placeholder.
```

Do not commit any `secrets.h` file. Both Wi-Fi and OTA credentials are required. See `SECURITY.md` for required rotation work caused by historical exposure.

## Verify and build

```bash
./scripts/verify.sh --scan-only  # configuration and disclosure checks only
./scripts/verify.sh              # checks plus the esp32-full PlatformIO build
```

The build script may create temporary `secrets.h` files from examples when local files are absent; it removes only the files it created. It never uploads firmware, connects to a controller, or changes device/network settings.

To build after creating `secrets.h`:

```bash
pio run --project-dir esp32-full
```

Uploads and OTA deployment are intentionally manual and outside the verification contract.
