#ifndef ABYSSAL_RC522_H
#define ABYSSAL_RC522_H
#include "AppTypes.h"

AppStatus rc522_init(void);

AppStatus rc522_poll(RfidUid *uid);
const char *rc522_scan_error(void);

AppStatus rc522_decode_target_record(const uint8_t data[16], uint16_t *target_level);

AppStatus rc522_read_target_level(const RfidUid *uid, uint16_t *target_level);

AppStatus rc522_provision_target_level(const RfidUid *uid, uint16_t target_level);
#endif
