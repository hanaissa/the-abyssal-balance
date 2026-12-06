# Curriculum exceptions

## RFID SPI/library retention - approved 6 December 2026

Approval reference: the user's response to the explicit RFID exception question:
"Yes, approve the existing RFID SPI/library exception".

Scope: retain the existing RC522 communication dependency while simplifying the
student-written RFID driver. This is not approval for new protocols, optional
vendor capabilities, other modules, or USB console APIs.

Approved transport: `hardware/spi.h`, `hardware_spi`, `spi0`, `spi_inst_t`,
`SPI_MSB_FIRST`, `GPIO_FUNC_SPI`, `spi_init`, `spi_set_format`,
`spi_write_blocking`, `spi_read_blocking`.

Approved direct library APIs: `MFRC522_Init`, `PCD_Init`, `PCD_ReadRegister`,
`PICC_RequestA`, `PICC_ReadCardSerial`, `PICC_HaltA`, `PICC_GetType`,
`PICC_GetTypeName`, `PCD_StopCrypto1`, `PICC_WakeupA`, `PCD_Authenticate`,
`MIFARE_Read`, `MIFARE_Write`, and their existing internal communication helpers.
Required existing library types, status values, register/command constants and
UID fields are included. The approved internal chain is register read/write,
bit-mask updates, FIFO access, CRC, transceive, REQA/WUPA, selection, antenna
enable and chip select. Retained foreign constructs in that active chain are
the vendor variable-length transmit buffer, `static inline`, `asm volatile`
chip-select delays, and vendor `memcpy` in `PCD_MIFARE_Transceive`.

Reason: Tutorial 8 pp24-25 teaches SPI concepts but supplies no executable Pico
SPI API or RC522 protocol implementation. Retaining this isolated dependency
keeps the student driver explainable without rewriting the card protocol.

Affected files: `drivers/rfid/RC522.c`, RFID-dependent calls in
`tests/RFID_Test/main.c`, `third_party/pico-mfrc522/mfrc522.c`,
`third_party/pico-mfrc522/mfrc522.h`, and existing RFID dependency entries in
root `CMakeLists.txt`. Affected foreign uses outside `RC522.c` are marked
`NOT IN CURRICULUM`; the later user override below applies to `RC522.c`.
Build approval covers the existing RFID `target_sources` entry and library
include/link configuration; unrelated shared build mechanisms remain legacy.

Not approved: optional vendor dumps, value/UID modification, self-test and
recovery features; their existing source is not newly called or expanded.
The existing `#if defined(...)` / `#else` host/device guard and diagnostic USB
APIs (`pico/stdio_usb.h`, `stdio_usb_connected`, `getchar_timeout_us`) remain
unapproved legacy uses, unchanged by this repair. No blanket compliance claim
is made for the repository or complete setup console.

No change to card bytes or target units is authorized by this exception.
Version-1 records retain their documented raw-ADC units pending a coordinated
team format decision. The driver's normal read path returns the stored number;
it does not control pumps or convert water measurements.

## RFID goto and comment override - approved 6 December 2026

Approval reference: the user's explicit instruction, "remove all comments and
use goto", while working on `drivers/rfid/RC522.c`.

Scope: use `goto cleanup` in `block4_transaction` to release the card and stop
Crypto1 after a selection attempt, including selection failure, mismatched UID
and unsupported card type. This supersedes the earlier no-goto restriction for
this function only. No other C construct or dependency is newly approved.

The same instruction overrides the source-comment requirement, including
`NOT IN CURRICULUM`, in `drivers/rfid/RC522.c`. All comments in that file were
removed. The approval history remains in this document; annotations in other
files and their restrictions are unchanged. This override does not make goto
or SPI curriculum-covered.

## Read-only scope reduction - 6 December 2026

The user requested only "initialize -> detect card -> read stored number ->
return 500/750/1000" and removal of unnecessary parts. The RFID public API now
contains only `rc522_init`, `rc522_poll` and `rc522_read_target_level`, preserving
their existing signatures and all application/water-demo callers. Metadata,
public raw-block diagnostics and provisioning APIs were removed with their
only callers in the RFID demo. The demo no longer uses USB connection/input
APIs. New reads accept only stored 500, 750 or 1000; other records are rejected.
Card layout, units tag and wiring are unchanged. The approved `goto cleanup`
remains in the private, now read-only `block4_transaction` function.

Prior approval entries are history, not a requirement to retain write features.
The remaining active vendor path excludes `MIFARE_Write`, `PICC_GetType`,
`PICC_GetTypeName` and `PCD_MIFARE_Transceive`; unused vendor implementations
were not expanded or deleted. No new curriculum exception is introduced.
