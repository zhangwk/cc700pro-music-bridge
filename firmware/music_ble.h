#ifndef CC700_MUSIC_BLE_H
#define CC700_MUSIC_BLE_H

#include "music_link.h"

bool music_ble_init(void);
void music_ble_set_active(bool active);
bool music_ble_write(void *context, uint8_t command);
void music_ble_update_page(music_link_t *link);

#endif
