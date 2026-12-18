#include "history_sd.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "sd";
static bool s_mounted;

bool history_sd_mounted(void) { return s_mounted; }

#if CONFIG_APP_SD_ENABLE
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"

#define MOUNT "/sdcard"

void history_sd_init(void)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
#if CONFIG_APP_SD_LDO_CHAN >= 0
    sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = CONFIG_APP_SD_LDO_CHAN};
    sd_pwr_ctrl_handle_t pwr = NULL;
    if (sd_pwr_ctrl_new_on_chip_ldo(&ldo, &pwr) != ESP_OK) {
        ESP_LOGW(TAG, "SD power LDO init failed");
        return;
    }
    host.pwr_ctrl_handle = pwr;
#endif
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();   /* slot 0: IOMUX pins 39-44 */
    slot.width = 4;
    const esp_vfs_fat_sdmmc_mount_config_t mc = {
        .format_if_mount_failed = false,
        .max_files = 3,
        .allocation_unit_size = 16 * 1024,
    };
    sdmmc_card_t *card;
    esp_err_t err = esp_vfs_fat_sdmmc_mount(MOUNT, &host, &slot, &mc, &card);
    if (err != ESP_OK) {
        ESP_LOGI(TAG, "no microSD card (%s): CSV export disabled", esp_err_to_name(err));
        return;
    }
    s_mounted = true;
    ESP_LOGI(TAG, "microSD mounted, %llu MB", ((unsigned long long)card->csd.capacity) * card->csd.sector_size / (1024 * 1024));
}

void history_sd_append(bool daily, const hist_rec_t *r)
{
    if (!s_mounted) return;
    time_t t = r->ts;
    struct tm tm;
    localtime_r(&t, &tm);
    char dir[32], path[64];
    snprintf(dir, sizeof dir, MOUNT "/%04d", tm.tm_year + 1900);
    mkdir(dir, 0775);
    if (daily) snprintf(path, sizeof path, "%s/JOURS.CSV", dir);
    else snprintf(path, sizeof path, "%s/H%02d.CSV", dir, tm.tm_mon + 1);

    struct stat sb;
    bool is_new = stat(path, &sb) != 0;
    FILE *f = fopen(path, "a");
    if (!f) {
        ESP_LOGW(TAG, "cannot open %s", path);
        return;
    }
    if (is_new) {
        fputs("date;wh;wh_hc;eau_l;papp_moy_va;papp_max_va;iinst_max_a;index_linky_wh;index_eau_l\n", f);
    }
    char date[24];
    strftime(date, sizeof date, daily ? "%Y-%m-%d" : "%Y-%m-%d %H:%M", &tm);
    fprintf(f, "%s;%lu;%lu;%lu;%u;%u;%u;%llu;%llu\n", date,
            (unsigned long)r->wh, (unsigned long)r->wh_offpeak, (unsigned long)r->water_l,
            r->papp_avg, r->papp_max, r->iinst_max,
            (unsigned long long)r->linky_total_wh, (unsigned long long)r->water_index_l);
    fclose(f);
}
#else
void history_sd_init(void) {}
void history_sd_append(bool daily, const hist_rec_t *r) { (void)daily; (void)r; }
#endif
