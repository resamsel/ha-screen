#pragma once
#include <stdbool.h>
#include <stddef.h>

/* Issue #109: what HA writes into input_text.<name>_ota_url. A release tag ("v1.4.0",
 * "latest") becomes that release's image URL (asset = the board's image file name); a full
 * https:// URL must point at a host the board already trusts (GitHub). The icons come from
 * the same directory as the image. False for anything else; out then holds nothing. */
bool ota_ref_url(const char *ref, const char *asset, char *out, size_t n);
