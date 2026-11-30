#ifndef CC700_MUSIC_BLUEDROID_H
#define CC700_MUSIC_BLUEDROID_H

#include "esp_gattc_api.h"
#include "music_ble.h"

/* Register once after the host has enabled Bluedroid and installed its own
 * callbacks. The caller chooses an app ID that the host does not use. */
esp_err_t music_bluedroid_register(uint16_t app_id);

/* Forward events from the existing GATTC callback, including registration. */
void music_bluedroid_gatt_event(esp_gattc_cb_event_t event, esp_gatt_if_t interface,
                               const esp_ble_gattc_cb_param_t *data);

/* Forward connectable scan reports under the host's existing scan policy.
 * Pass only the advertisement bytes (before any scan response). Returns
 * true when the music client claimed the report and requested a connection. */
bool music_bluedroid_offer_peer(esp_bd_addr_t address, esp_ble_addr_type_t address_type,
                               const uint8_t *advertisement, size_t length);
bool music_bluedroid_needs_scan(void);

#ifdef CC700_INCOMING_LINK
void music_bluedroid_observe_link(esp_gattc_cb_event_t event,
                                  const esp_ble_gattc_cb_param_t *data);
#endif

/* The host can use this when routing a pairing request. Its existing policy
 * still decides whether to accept the request. */
bool music_bluedroid_owns_peer(const esp_bd_addr_t address);
bool music_bluedroid_owns_interface(esp_gatt_if_t interface);

#ifdef CC700_POWER_KEY_CONTROLS
void music_bluedroid_key_next(void);
void music_bluedroid_key_toggle(void);
void music_bluedroid_service(bool ride_active);
void music_bluedroid_update_view(music_link_t *link, bool initial);
#endif

#endif
