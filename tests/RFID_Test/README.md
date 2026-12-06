# RFID reader

The complete application workflow is:

1. `rc522_init()` initializes the RC522.
2. `rc522_poll(&uid)` detects a new card and returns its UID.
3. `rc522_read_target_level(&uid, &target)` reads its stored 500, 750 or 1000.

The test prints `Target: 500`, `Target: 750` or `Target: 1000`. There are no
card-writing commands, metadata displays, block dumps or host command parser.
The existing cards must already contain valid records. Firmware never invents
a target from the UID and never writes to a card.

## Status and card requirements

`APP_OK` means success. Polling returns `APP_NOT_READY` for no new card,
including an already-read held card. Read errors return `APP_ERROR`; blank,
malformed or other target values return `APP_NOT_READY`. Other selected card
families return `APP_UNSUPPORTED`. Outputs are cleared on failure.

Only four-byte-UID, SAK-08 Classic 1K-compatible cards support target reading.
The reader reselects and checks the same UID, authenticates sector 1 using
factory Key A `FF FF FF FF FF FF`, and reads block 4 into an 18-byte buffer
(16 data bytes plus CRC). It halts the card and stops Crypto1 using the
approved `goto cleanup` path after selection attempts. Present one card at a
time, keep it in range until its number prints, then remove it fully before
tapping again. A different key or changed access permissions can prevent reads.

## Existing record format

The first 16 bytes are unchanged: `ABWL`, version byte 1, units byte 0, a
little-endian target in bytes 6-7, its bytewise complements in bytes 8-9, and
six reserved zero bytes. All fields and the library's read CRC are checked.
Only 500, 750 and 1000 are now accepted, as requested for the three cards.
The historical units byte remains the raw-ADC tag. This repair does not
relabel existing records or change water calibration; the team still needs
to resolve that unit contract before using these numbers for water control.

## Wiring and build

Use 3.3 V power/logic and common ground. Wiring follows `AppConfig.h`:
MISO GP16, NSS GP17, SCK GP18, MOSI GP19, reset GP20; IRQ is unconnected.
SPI0 requests 1 MHz, mode 0. No pin assignments were changed.

Build the existing `RFID_Test` target with the Pico SDK, for example:

```powershell
cmake --build build/rfid-pico --target RFID_Test
```

The output is `build/rfid-pico/tests/RFID_Test.uf2`. After flashing, connect a
USB serial monitor. The firmware no longer waits for a USB connection before
initialization. Remove/re-tap a card if its first output was missed.

## Course scope

Tutorial 2 pp11-18 covers arrays and pointers; Tutorial 4 pp21-25 covers
HAL/MCAL; Tutorial 8 pp24-25 covers SPI concepts. The existing SPI/library is an
explicitly approved exception. The user also approved `goto cleanup` and
removed the source-comment requirement in `RC522.c`; see
`docs/curriculum-exceptions.md`. The existing host/device preprocessor guard
remains a legacy item. USB connection/input APIs were removed from this demo.

Physical testing of these changes is still pending.
