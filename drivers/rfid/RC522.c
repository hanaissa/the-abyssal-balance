#include "RC522.h"
#include <stddef.h>

static void clear_card_id(RfidUid *card_id) {
    card_id->length = 0;
    for (unsigned i = 0; i < 10; ++i) {
        card_id->uid[i] = 0;
    }
}

static bool get_target(const uint8_t card_data[18], uint16_t *target_level) {
    if (card_data[0] != 'A' || card_data[1] != 'B' || card_data[2] != 'W' || card_data[3] != 'L' ||
        card_data[4] != 1 || card_data[5] != 0 ||
        (unsigned)card_data[6] + card_data[8] != 255 || (unsigned)card_data[7] + card_data[9] != 255) {
        return false;
    }
    for (unsigned i = 10; i < 16; ++i) {
        if (card_data[i] != 0) { return false; }
    }
    uint16_t stored_target = (uint16_t)((uint16_t)card_data[6] | (uint16_t)card_data[7] << 8);
    if (stored_target != 500 && stored_target != 750 && stored_target != 1000) { return false; }
    *target_level = stored_target;
    return true;
}

#if defined(ABYSSAL_USE_PICO_SDK) && ABYSSAL_USE_PICO_SDK
#include "mfrc522.h"

static MFRC522Ptr_t reader;
static bool reader_initialized;
static uint8_t reader_version;

static bool check_reader(void) {
    return reader && reader_version != 0 && reader_version != 0xff &&
           PCD_ReadRegister(reader, VersionReg) == reader_version &&
           PCD_ReadRegister(reader, TModeReg) == 0x80 &&
           (PCD_ReadRegister(reader, TxControlReg) & 3) == 3;
}

static bool check_card_timeout(void) {
    return check_reader() && (PCD_ReadRegister(reader, ComIrqReg) & 1) &&
           !(PCD_ReadRegister(reader, ErrorReg) & 0xdb);
}

AppStatus rc522_init(void) {
    reader_initialized = false;
    if (!reader) { reader = MFRC522_Init(); }
    if (!reader) { return APP_ERROR; }
    PCD_Init(reader, spi0);
    reader_version = PCD_ReadRegister(reader, VersionReg);
    reader_initialized = check_reader();
    return reader_initialized ? APP_OK : APP_ERROR;
}

AppStatus rc522_poll(RfidUid *card_id) {
    if (!card_id) { return APP_ERROR; }
    clear_card_id(card_id);
    if (!reader_initialized || !check_reader()) { return APP_ERROR; }
    uint8_t card_response[2];
    uint8_t received_length = sizeof card_response;
    StatusCode status = PICC_RequestA(reader, card_response, &received_length);
    if (status == STATUS_TIMEOUT) {
        return check_card_timeout() ? APP_NOT_READY : APP_ERROR;
    }
    if (status != STATUS_OK || received_length != sizeof card_response || !PICC_ReadCardSerial(reader)) {
        return APP_ERROR;
    }
    uint8_t card_id_length = reader->uid.size;
    if (card_id_length != 4 && card_id_length != 7 && card_id_length != 10) { return APP_ERROR; }
    if (PICC_HaltA(reader) != STATUS_OK || !check_card_timeout()) { return APP_ERROR; }
    card_id->length = card_id_length;
    for (uint8_t i = 0; i < card_id_length; ++i) {
        card_id->uid[i] = reader->uid.uidByte[i];
    }
    return APP_OK;
}

static AppStatus read_card_data(const RfidUid *card_id, uint8_t card_data[18]) {
    if (!card_id || card_id->length != 4) { return APP_ERROR; }
    for (unsigned i = 0; i < card_id->length; ++i) {
        if (card_id->uid[i] > 255) { return APP_ERROR; }
    }
    if (!reader_initialized || !check_reader()) { return APP_ERROR; }
    PCD_StopCrypto1(reader);
    uint8_t card_response[2];
    uint8_t received_length = sizeof card_response;
    StatusCode status = PICC_WakeupA(reader, card_response, &received_length);
    if (status != STATUS_OK || received_length != sizeof card_response) {
        return status == STATUS_TIMEOUT && check_card_timeout() ? APP_NOT_READY : APP_ERROR;
    }

    AppStatus result = APP_ERROR;
    MIFARE_Key key = {{0xff, 0xff, 0xff, 0xff, 0xff, 0xff}};
    if (!PICC_ReadCardSerial(reader)) { goto cleanup; }
    if (reader->uid.size != card_id->length) { goto cleanup; }
    for (unsigned i = 0; i < card_id->length; ++i) {
        if (reader->uid.uidByte[i] != card_id->uid[i]) { goto cleanup; }
    }
    if ((reader->uid.sak & 0x7f) != 0x08) {
        result = APP_UNSUPPORTED;
        goto cleanup;
    }
    status = PCD_Authenticate(reader, PICC_CMD_MF_AUTH_KEY_A, 4, &key, &reader->uid);
    if (status != STATUS_OK) { goto cleanup; }
    received_length = 18;
    status = MIFARE_Read(reader, 4, card_data, &received_length);
    if (status == STATUS_OK && received_length == 18) { result = APP_OK; }

cleanup:
    status = PICC_HaltA(reader);
    PCD_StopCrypto1(reader);
    if (status != STATUS_OK || !check_reader()) { result = APP_ERROR; }
    return result;
}

#else

AppStatus rc522_init(void) { return APP_UNSUPPORTED; }
AppStatus rc522_poll(RfidUid *card_id) {
    if (!card_id) { return APP_ERROR; }
    clear_card_id(card_id);
    return APP_UNSUPPORTED;
}
static AppStatus read_card_data(const RfidUid *card_id, uint8_t card_data[18]) {
    (void)card_data;
    if (!card_id || card_id->length != 4) { return APP_ERROR; }
    for (unsigned i = 0; i < card_id->length; ++i) {
        if (card_id->uid[i] > 255) { return APP_ERROR; }
    }
    return APP_UNSUPPORTED;
}

#endif

AppStatus rc522_read_target_level(const RfidUid *card_id, uint16_t *target_level) {
    if (!target_level) { return APP_ERROR; }
    *target_level = 0;
    uint8_t card_data[18];
    AppStatus status = read_card_data(card_id, card_data);
    if (status != APP_OK) { return status; }
    return get_target(card_data, target_level) ? APP_OK : APP_NOT_READY;
}
