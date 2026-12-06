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

Scope: use `goto cleanup` in `block4_transaction` (now named `read_card_data`) to release the card and stop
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
remains in the private, now read-only `read_card_data` function, formerly
called `block4_transaction`. Renaming does not expand its approved scope.

Prior approval entries are history, not a requirement to retain write features.
The remaining active vendor path excludes `MIFARE_Write`, `PICC_GetType`,
`PICC_GetTypeName` and `PCD_MIFARE_Transceive`; unused vendor implementations
were not expanded or deleted. No new curriculum exception is introduced.

## Local laptop OCR - approved 6 December 2026

Approval reference: the user's "i approve" response to the explicit request to
install the laptop OCR model/packages and add picture/text USB transport.
The user also requested the simplest possible workflow.

Scope: `tools/ocr/laptop.py`, its Python environment/requirements, camera USB
receiver and preview, `drivers/camera/LaptopOCR.c`, OCR public polling helpers,
camera CMake mode selection, main capture polling, and OCR/protocol tests.
No cloud image uploads, hardware flashing, or camera-register changes.

Approved host dependencies: PyTorch (`torch`), Hugging Face `transformers`
(`TrOCRProcessor.from_pretrained`, processor encoding/`batch_decode`,
`VisionEncoderDecoderModel.from_pretrained`, `eval` and `generate`),
`torch.inference_mode`/CPU thread configuration, Pillow image open/save/crop/
rotate/convert/invert/frombytes, NumPy/OpenCV image conversion, adaptive
threshold and connected-component line detection, and pyserial stream I/O.
Initial model: `microsoft/trocr-small-handwritten`, pinned revision
`cbb95519796173e7d96dcac9257af115d57f9ca2`. The Python environment and model
cache are in the project's ignored `build` directory; pip may also use its
normal user-level download cache. The model runs locally. Python is not placed
on the Pico.

Approved Pico symbols: `pico/stdio_usb.h`, `stdio_usb_connected`,
`stdio_put_string`, `stdio_flush`, `getchar_timeout_us`, and the byte-to-char
view necessary for raw USB output. `pico_enable_stdio_usb` supplies matching
USB linkage. Existing `#if`/`#ifdef`/`#else` source selection and CMake
`option`/`if`/`else`/`set`/source selection are approved only for this OCR mode.
`NOT IN CURRICULUM` markers identify affected foreign uses. Existing legacy
camera C++/PIO/DMA implementations are unchanged, not blanket-approved here.

Reason: Tutorial 8's serial examples do not implement handwritten-text OCR or
binary USB image transfer; the existing Pico model cannot return lowercase.
The laptop recognizer handles one English handwriting line at a time, keeps
case and digits, and still requires evaluation with representative captures.
No claim of perfect recognition of all handwriting is authorized or made.

The bridge uses CRC-checked pictures, monotonically changing request IDs,
bounded replies and a 120-second transaction deadline. Cancellation invalidates
the old request; callers retain the frame until completion or cancellation.
Only one USB reader may own the port. USB SDK output can itself block up to its
configured timeout (500 ms by default); inference waiting is polled, not a
120-second blocking call. Physical reset-response timing remains to be measured.
The 16-column LCD can show only a limited part of a long result; the laptop
also saves the complete text and original photo. Model output is a prediction,
not a guarantee; the existing reward logic is not a handwriting accuracy test.

### Larger model evaluation - separately approved 6 December 2026

After the small model misread all three saved development photos, the user
explicitly selected "Approve testing the larger handwriting model".
This permits downloading and evaluating `microsoft/trocr-base-handwritten`
(about 1.3 GB), revision `eaacaf452b06415df8f10bb6fad3a4c11e609406`, using
the same approved local Python APIs and transport. No new service or cloud
image upload is introduced. The earlier small-model comparison is saved as
`output/ocr/laptop-evaluation.json`; it is not evidence of broad accuracy.

Final saved-photo comparison: both models produced 0/3 exact matches on the
three existing development captures. The larger model read the generated,
clear printed `Hello 123` software check correctly after fixing the crop's
large-character filter. This is not handwriting accuracy evidence. Firmware
builds and mock protocol tests pass, but arbitrary handwriting is not fixed.
The user stated "i dont hsve the hardware", so no flashing, new capture or
physical LCD test was performed. Recognition needs representative clear
handwriting images and further validation before being treated as reliable.
