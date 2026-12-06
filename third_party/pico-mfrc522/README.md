# Vendored Pico C RC522 library

Upstream: https://github.com/BenjaminModica/pico-mfrc522

Pinned revision: `70c0d8deda9479e18113bd854bdd1afa262bef37`.

License: Unlicense / public domain; see the unchanged `UNLICENSE.md`.
Only `mfrc522.c`, `mfrc522.h` and the license are copied from upstream.

Actual upstream API used by the application wrapper:

```c
MFRC522Ptr_t MFRC522_Init();
void PCD_Init(MFRC522Ptr_t mfrc, spi_inst_t *spi);
StatusCode PICC_RequestA(MFRC522Ptr_t mfrc, uint8_t *bufferATQA, uint8_t *bufferSize);
bool PICC_ReadCardSerial(MFRC522Ptr_t mfrc);
StatusCode PICC_HaltA(MFRC522Ptr_t mfrc);
```

`PICC_IsNewCardPresent()` is also available, but returns only a boolean. The
wrapper uses `PICC_RequestA()` to retain timeout/error information. The UID is in
`mfrc->uid.uidByte[0..mfrc->uid.size-1]`. `PCD_ReadRegister()` is used for basic
reader-health and hardware-timer checks; the library conflates software and RF
timeouts into `STATUS_TIMEOUT`.

Local integration fixes, kept in this dependency rather than reimplementing
the protocol in `drivers/rfid/RC522.c`:

- Source GPIOs from `AppConfig.h` instead of duplicating numeric pin assignments.
- Initialize the reset pin as an output before toggling it.
- Honor the SPI instance passed to `PCD_Init()` (SPI0, 1 MHz in this project).
- Wait 50 ms after software reset before writing configuration registers.
- Fix nested chip select and retain partial-byte alignment in `PCD_ReadNRegister()`.
- Keep private chip-select declarations in the `.c` file rather than the public header.
- Declare the already-implemented `PICC_GetType()` in the public header for
  the production driver's read-only card-identification metadata.

The simplified wrapper only initializes, polls and reads block 4. It no longer
calls `MIFARE_Write()`, card-type metadata or dump functions. Optional writing,
UID-changing and value-operation code remains in the vendored source but is
not called by the wrapper. Builds require no network fetch.

The existing RFID communication dependency was explicitly approved on
6 December 2026; see `docs/curriculum-exceptions.md` at the repository root.
Active foreign calls and retained transport constructs carry
`NOT IN CURRICULUM` annotations. These comments do not approve optional APIs.
