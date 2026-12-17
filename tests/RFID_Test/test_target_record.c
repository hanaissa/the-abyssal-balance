#include <stddef.h>
#include <stdio.h>
#include "RC522.h"

static unsigned checks, failures;

static void check(bool condition, const char *message) {
    ++checks;
    if (!condition) { ++failures; printf("FAIL: %s\n", message); }
}

int main(void) {
    const uint8_t records[3][16] = {
        {'A','B','W','L',1,0,0xf4,0x01,0x0b,0xfe,0,0,0,0,0,0},
        {'A','B','W','L',1,0,0xee,0x02,0x11,0xfd,0,0,0,0,0,0},
        {'A','B','W','L',1,0,0xe8,0x03,0x17,0xfc,0,0,0,0,0,0}
    };
    const uint16_t expected[] = {500,750,1000};
    uint16_t target = 999;
    for (unsigned i = 0; i < 3; ++i) {
        check(rc522_decode_target_record(records[i], &target) == APP_OK &&
              target == expected[i], "stored calibrated target is returned unchanged");
        for (unsigned byte = 0; byte < 16; ++byte) {
            uint8_t corrupt[16];
            for (unsigned j = 0; j < 16; ++j) { corrupt[j] = records[i][j]; }
            corrupt[byte] ^= 1u;
            target = 999;
            check(rc522_decode_target_record(corrupt, &target) == APP_NOT_READY && target == 0,
                  "single-byte corruption cannot authorize a card");
        }
    }
    const uint16_t boundaries[] = {0,1,250,500,638,750,825,999,1000,1001,4095,65535u};
    for (unsigned i = 0; i < sizeof boundaries / sizeof boundaries[0]; ++i) {
        uint8_t record[16] = {'A','B','W','L',1,0,0,0,0,0,0,0,0,0,0,0};
        record[6] = (uint8_t)boundaries[i];
        record[7] = (uint8_t)(boundaries[i] >> 8);
        record[8] = (uint8_t)~record[6];
        record[9] = (uint8_t)~record[7];
        AppStatus status = rc522_decode_target_record(record, &target);
        if (boundaries[i] <= 1000) {
            check(status == APP_OK && target == boundaries[i], "calibrated range boundary");
        } else {
            check(status == APP_NOT_READY && target == 0, "out-of-scale target rejected");
        }
    }
    uint8_t blank[16] = {0};
    check(rc522_decode_target_record(blank, &target) == APP_NOT_READY && target == 0,
          "blank card has no target");
    for (unsigned i = 0; i < 16; ++i) { blank[i] = 0xff; }
    check(rc522_decode_target_record(blank, &target) == APP_NOT_READY && target == 0,
          "erased card has no target");
    target = 999;
    check(rc522_decode_target_record(NULL, &target) == APP_ERROR && target == 0,
          "NULL record clears output");
    check(rc522_decode_target_record(records[0], NULL) == APP_ERROR, "NULL output rejected");
    printf("RFID target records: %u checks, %u failures.\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
