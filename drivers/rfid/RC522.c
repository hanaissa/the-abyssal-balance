#include "RC522.h"
#include <stddef.h>
#include <string.h>

AppStatus rc522_decode_target_record(const uint8_t data[16], uint16_t *target) {
    if (target == NULL) { return APP_ERROR; }
    *target = 0;
    if (data == NULL) { return APP_ERROR; }
    if (data[0] != 'A' || data[1] != 'B' || data[2] != 'W' || data[3] != 'L' ||
        data[4] != 1 || data[5] != 0 ||
        (unsigned)data[6] + data[8] != 255 || (unsigned)data[7] + data[9] != 255) {
        return APP_NOT_READY;
    }
    for (unsigned i = 10; i < 16; ++i) { if (data[i]) { return APP_NOT_READY; } }
    uint16_t value = (uint16_t)((uint16_t)data[6] | (uint16_t)data[7] << 8);
    if (value > 1000) { return APP_NOT_READY; }
    *target = value;
    return APP_OK;
}

#if defined(ABYSSAL_USE_PICO_SDK) && ABYSSAL_USE_PICO_SDK
#include "mfrc522.h"

static MFRC522Ptr_t reader;
static bool initialized;
static uint8_t reader_version;
static char scan_error_text[17] = "RFID scan error";
const char *rc522_scan_error(void) { return scan_error_text; }
static AppStatus scan_failed(const char *stage, int status) {
    snprintf(scan_error_text, sizeof scan_error_text, "%s %d", stage, status);
    return APP_ERROR;
}

static bool reader_healthy(void) {
    return reader && PCD_ReadRegister(reader, VersionReg) == reader_version &&
           reader_version != 0 && reader_version != 0xFF &&
           PCD_ReadRegister(reader, TModeReg) == 0x80 &&
           (PCD_ReadRegister(reader, TxControlReg) & 3) == 3;
}

static bool card_timeout(void) {
    return reader_healthy() && (PCD_ReadRegister(reader, ComIrqReg) & 1) &&
           !(PCD_ReadRegister(reader, ErrorReg) & 0xDB);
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
    if (!uid) { return scan_failed("UID argument", -1); }
    *uid = (RfidUid){0};
    if (!initialized || !reader_healthy()) { return scan_failed("Reader health", -1); }

    uint8_t atqa[2], length = sizeof(atqa);
    StatusCode status = PICC_RequestA(reader, atqa, &length);
    if (status == STATUS_TIMEOUT) {
        return card_timeout() ? APP_NOT_READY : scan_failed("REQA timeout", (int)status);
    }
    if (status != STATUS_OK) {
        if (reader_healthy()) { printf("RFID diagnostic: REQA status %d, retrying\n", (int)status); return APP_NOT_READY; }
        return scan_failed("REQA status", (int)status);
    }
    if (length != sizeof atqa) {
        if (reader_healthy()) { printf("RFID diagnostic: ATQA length %d, retrying\n", (int)length); return APP_NOT_READY; }
        return scan_failed("ATQA length", (int)length);
    }
    status = PICC_Select(reader, &reader->uid, 0);
    if (status != STATUS_OK) {
        if (reader_healthy()) { printf("RFID diagnostic: UID select %d, retrying\n", (int)status); return APP_NOT_READY; }
        return scan_failed("UID select", (int)status);
    }
    uint8_t size = reader->uid.size;
    if (size != 4 && size != 7 && size != 10) { return scan_failed("UID length", (int)size); }

    status = PICC_HaltA(reader);
    if (status != STATUS_OK) { return scan_failed("HALT status", (int)status); }
    if (!card_timeout()) { return scan_failed("HALT check", -1); }
    uid->length = size;
    for (uint8_t i = 0; i < size; ++i) { uid->uid[i] = reader->uid.uidByte[i]; }
    return APP_OK;
}

static AppStatus block4_transaction(const RfidUid *uid, uint8_t data[16],
                                    const uint8_t *provision) {
    if (!data) { return APP_ERROR; }
    memset(data, 0, 16);
    if (!uid || uid->length != 4) { return APP_ERROR; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (uid->uid[i] > 255) { return APP_ERROR; }
    }
    if (!initialized || !reader_healthy()) { return APP_ERROR; }

    PCD_StopCrypto1(reader);
    uint8_t atqa[2], atqa_length = sizeof atqa;
    StatusCode status = PICC_WakeupA(reader, atqa, &atqa_length);
    if (status != STATUS_OK || atqa_length != sizeof atqa) {
        return status == STATUS_TIMEOUT && card_timeout() ? APP_NOT_READY : APP_ERROR;
    }
    if (!PICC_ReadCardSerial(reader)) { return APP_ERROR; }

    AppStatus result = APP_ERROR;
    uint8_t buffer[18], length = sizeof buffer;
    if (reader->uid.size != uid->length) { goto cleanup; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (reader->uid.uidByte[i] != uid->uid[i]) { goto cleanup; }
    }
    if ((reader->uid.sak & 0x7f) != 0x08) {
        result = APP_UNSUPPORTED;
        goto cleanup;
    }
    MIFARE_Key key = {{0xff, 0xff, 0xff, 0xff, 0xff, 0xff}};
    status = PCD_Authenticate(reader, PICC_CMD_MF_AUTH_KEY_A, 4, &key, &reader->uid);
    if (status != STATUS_OK) { goto cleanup; }
    status = MIFARE_Read(reader, 4, buffer, &length);
    if (status != STATUS_OK || length != sizeof buffer) { goto cleanup; }
    if (provision && memcmp(buffer, provision, 16) != 0) {
        bool zero = true, ff = true;
        for (unsigned i = 0; i < 16; ++i) {
            zero = zero && buffer[i] == 0;
            ff = ff && buffer[i] == 0xff;
        }
        if (!zero && !ff) { goto cleanup; }
        uint8_t record[16];
        memcpy(record, provision, sizeof record);
        status = MIFARE_Write(reader, 4, record, sizeof record);
        if (status != STATUS_OK) { goto cleanup; }
        length = sizeof buffer;
        status = MIFARE_Read(reader, 4, buffer, &length);
        if (status != STATUS_OK || length != sizeof buffer ||
            memcmp(buffer, provision, 16) != 0) { goto cleanup; }
    }
    result = APP_OK;

cleanup:
    status = PICC_HaltA(reader);
    PCD_StopCrypto1(reader);
    if (status != STATUS_OK || !reader_healthy()) { result = APP_ERROR; }
    if (result == APP_OK) { memcpy(data, buffer, 16); }
    return result;
}

static AppStatus read_block4(const RfidUid *uid, uint8_t data[16]) {
    return block4_transaction(uid, data, NULL);
}

AppStatus rc522_provision_target_level(const RfidUid *uid, uint16_t target_level) {
    if (target_level > 1000) { return APP_ERROR; }
    uint8_t record[16] = {'A', 'B', 'W', 'L', 1, 0};
    record[6] = (uint8_t)target_level;
    record[7] = (uint8_t)(target_level >> 8);
    record[8] = (uint8_t)~record[6];
    record[9] = (uint8_t)~record[7];
    uint8_t verified[16];
    return block4_transaction(uid, verified, record);
}

#else

AppStatus rc522_init(void) { return APP_UNSUPPORTED; }
const char *rc522_scan_error(void) { return "RFID unsupported"; }
AppStatus rc522_poll(RfidUid *uid) {
    if (!uid) { return APP_ERROR; }
    *uid = (RfidUid){0};
    return APP_UNSUPPORTED;
}
static AppStatus read_block4(const RfidUid *uid, uint8_t data[16]) {
    if (!data) { return APP_ERROR; }
    memset(data, 0, 16);
    if (!uid || uid->length != 4) { return APP_ERROR; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (uid->uid[i] > 255) { return APP_ERROR; }
    }
    return APP_UNSUPPORTED;
}
AppStatus rc522_provision_target_level(const RfidUid *uid, uint16_t target_level) {
    if (!uid || uid->length != 4 || target_level > 1000) { return APP_ERROR; }
    for (unsigned i = 0; i < uid->length; ++i) {
        if (uid->uid[i] > 255) { return APP_ERROR; }
    }
    return APP_UNSUPPORTED;
}

#endif

AppStatus rc522_read_target_level(const RfidUid *uid, uint16_t *target_level) {
    if (!target_level) { return APP_ERROR; }
    *target_level = 0;
    if (!uid) { return APP_ERROR; }
    uint8_t data[16];
    AppStatus status = read_block4(uid, data);
    if (status != APP_OK) { return status; }
    return rc522_decode_target_record(data, target_level);
}
