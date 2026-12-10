#pragma once

/* ESPHome native API (plaintext, read-only diagnostics; issue #77 step 1).
 * Serves TCP 6053 and announces _esphomelib._tcp over mDNS so Home Assistant
 * discovers the board as an ESPHome device. Safe to call more than once: only
 * the first call (after Wi-Fi has an IP) starts the server. */
void esphome_api_start(void);
