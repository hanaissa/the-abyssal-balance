#include "RC522.h"
#include <stddef.h>

static void clear_uid(RfidUid *uid) {
    uid->length = 0;
    for (unsigned i = 0; i < 10; ++i) {
        uid->uid[i] = 0;
    }
}

static bool decode_target(const uint8_t data[18], uint16_t *target) {
    if (data[0] != 'A' || data[1] != 'B' || data[2] != 'W' || data[3] != 'L' ||
        data[4] != 1 || data[5] != 0 ||
        (unsigned)data[6] + data[8] != 255 || (unsigned)data[7] + data[9] != 255) {
        return false;
    }
    for (unsigned i = 10; i < 16; ++i) {
        if (data[i] != 0) { return false; }
    }
    uint16_t value = (uint16_t)((uint16_t)data[6] | (uint16_t)data[7] << 8);
    if (value != 500 && value != 750 && value != 1000) { return false; }
    *target = value;
    return true;
}

#if defined(ABYSSAL_USE_PICO_SDK) && ABYSSAL_USE_PICO_SDK
#include "mfrc522.h"

static MFRC522Ptr_t reader;
static bool initialized;
static uint8_t reader_version;

static bool reader_healthy(void) {
    return reader && reader_version != 0 && reader_version != 0xff &&
           PCD_ReadRegister(reader, VersionReg) == reader_version &&
           PCD_ReadRegister(reader, TModeReg) == 0x80 &&
           (PCD_ReadRegister(reader, TxControlReg) & 3) == 3;
}

static bool card_timeout(void) {
    return reader_healthy() && (PCD_ReadRegister(reader, ComIrqReg) & 1) &&
           !(PCD_ReadRegister(reader, ErrorReg) & 0xdb);
}

AppStatus rc522_init(void) {
    initialized = false;
    if (!reader) { reader = MFRC522_Init(); }
    if (!reader) { return APP_ERROR; }
    PCD_Init(reader, spi0);
    reader_version = PCD_ReadRegister(reader, VersionReg);
    initialized = reader_healthy();
    return initialized ? APP_OK : APP_ERROR;
}

AppStatus rc522_poll(RfidUid *uid) {
    if (!uid) { return APP_ERROR; }
    clear_uid(uid);
    if (!initialized || !reader_healthy()) { return APP_ERROR; }
    uint8_t atqa[2];
    uint8_t length = sizeof atqa;
    StatusCode status = PICC_RequestA(reader, atqa, &length);
    if (status == STATUS_TIMEOUT) {
        return card_timeout() ? APP_NOT_READY : APP_ERROR;
    }
    if (status != STATUS_OK || length != sizeof atqa || !PICC_ReadCardSerial(reader)) {
        return APP_ERROR;
    }
    uint8_t size = reader->uid.size;
    if (size != 4 && size != 7 && size != 10) { return APP_ERROR; }
    if (PICC_HaltA(reader) != STATUS_OK || !card_timeout()) { return APP_ERROR; }
    uid->length = size;
    for (uint8_t i = 0; i < size; ++i) { uid->uid[i] = reader->uid.uidByte[i]; }
    return APP_OK;
}

static AppStatus block4_transaction(const RfidUid *uid, uint8_t data[18]) {
    if (!uid || uid->length != 4) { return APP_ERROR; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (uid->uid[i] > 255) { return APP_ERROR; }
    }
    if (!initialized || !reader_healthy()) { return APP_ERROR; }
    PCD_StopCrypto1(reader);
    uint8_t atqa[2];
    uint8_t length = sizeof atqa;
    StatusCode status = PICC_WakeupA(reader, atqa, &length);
    if (status != STATUS_OK || length != sizeof atqa) {
        return status == STATUS_TIMEOUT && card_timeout() ? APP_NOT_READY : APP_ERROR;
    }

    AppStatus result = APP_ERROR;
    MIFARE_Key key = {{0xff, 0xff, 0xff, 0xff, 0xff, 0xff}};
    if (!PICC_ReadCardSerial(reader)) { goto cleanup; }
    if (reader->uid.size != uid->length) { goto cleanup; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (reader->uid.uidByte[i] != uid->uid[i]) { goto cleanup; }
    }
    if ((reader->uid.sak & 0x7f) != 0x08) {
        result = APP_UNSUPPORTED;
        goto cleanup;
    }
    status = PCD_Authenticate(reader, PICC_CMD_MF_AUTH_KEY_A, 4, &key, &reader->uid);
    if (status != STATUS_OK) { goto cleanup; }
    length = 18;
    status = MIFARE_Read(reader, 4, data, &length);
    if (status == STATUS_OK && length == 18) { result = APP_OK; }

cleanup:
    status = PICC_HaltA(reader);
    PCD_StopCrypto1(reader);
    if (status != STATUS_OK || !reader_healthy()) { result = APP_ERROR; }
    return result;
}

#else

AppStatus rc522_init(void) { return APP_UNSUPPORTED; }
AppStatus rc522_poll(RfidUid *uid) {
    if (!uid) { return APP_ERROR; }
    clear_uid(uid);
    return APP_UNSUPPORTED;
}
static AppStatus block4_transaction(const RfidUid *uid, uint8_t data[18]) {
    (void)data;
    if (!uid || uid->length != 4) { return APP_ERROR; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (uid->uid[i] > 255) { return APP_ERROR; }
    }
    return APP_UNSUPPORTED;
}

#endif

AppStatus rc522_read_target_level(const RfidUid *uid, uint16_t *target_level) {
    if (!target_level) { return APP_ERROR; }
    *target_level = 0;
    uint8_t data[18];
    AppStatus status = block4_transaction(uid, data);
    if (status != APP_OK) { return status; }
    return decode_target(data, target_level) ? APP_OK : APP_NOT_READY;
}
