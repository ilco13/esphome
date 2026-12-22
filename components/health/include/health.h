#pragma once
/*
 * What keeps the module recoverable from a distance:
 *  - a new firmware is confirmed only once network and web server work, otherwise
 *    the previous one comes back;
 *  - every image carries the board and perfboard it was built for, checked before OTA;
 *  - the last crash is kept in flash (partition "coredump") and shown in the admin page.
 * Blocked tasks are handled by the task watchdog (sdkconfig.defaults), which reboots.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/* Placed by the linker right after esp_app_desc_t, so it can be read from an image file. */
typedef struct {
    uint32_t magic;
    char board[16];
    uint8_t plaque;
    uint8_t reserved[11];
} app_variant_t;

typedef struct {
    bool present;
    char task[16];
    uint32_t pc;
    char reason[200];
    char elf_sha[17];       /* start of the SHA-256 of the crashed firmware's ELF */
    size_t size;            /* bytes of the full report */
} crash_info_t;

#define HEALTH_IMAGE_HEAD 320       /* first bytes of an image needed by health_check_image() */

void health_start(void);            /* call once all services are started */

/* First HEALTH_IMAGE_HEAD bytes of an uploaded image: is it for this board and this perfboard?
 * If not, a message for the user (French) is written to msg. */
bool health_check_image(const uint8_t *head, char *msg, size_t msz);

const crash_info_t *health_crash(void);
esp_err_t health_crash_read(size_t off, void *buf, size_t len);
esp_err_t health_crash_clear(void);

/* Version of an update that was rolled back, or NULL */
const char *health_rolled_back(void);
