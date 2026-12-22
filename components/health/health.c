#include "health.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_attr.h"
#include "esp_core_dump.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "metering.h"
#include "net_eth.h"

static const char *TAG = "health";

#define VARIANT_MAGIC 0x45505631u   /* "1VPE" */
#if CONFIG_APP_PLAQUE_V2
#define PLAQUE 2
#else
#define PLAQUE 1
#endif

/* kept by "-u app_variant" in CMakeLists.txt */
const __attribute__((section(".rodata_custom_desc"))) app_variant_t app_variant = {
    .magic = VARIANT_MAGIC, .board = CONFIG_APP_BOARD_NAME, .plaque = PLAQUE,
};

#define APP_DESC_OFF (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))
#define VARIANT_OFF  (APP_DESC_OFF + sizeof(esp_app_desc_t))
_Static_assert(VARIANT_OFF + sizeof(app_variant_t) <= HEALTH_IMAGE_HEAD, "HEALTH_IMAGE_HEAD too small");

bool health_check_image(const uint8_t *head, char *msg, size_t msz)
{
    esp_image_header_t ih;
    app_variant_t v;
    memcpy(&ih, head, sizeof ih);
    memcpy(&v, head + VARIANT_OFF, sizeof v);
    if (ih.magic != ESP_IMAGE_HEADER_MAGIC) {
        snprintf(msg, msz, "ce fichier n'est pas un firmware (attendu : linky_eau.bin)");
        return false;
    }
    if (v.magic != VARIANT_MAGIC) {
        snprintf(msg, msz, "firmware sans indication de carte (trop ancien ou étranger) : installation par USB uniquement");
        return false;
    }
    v.board[sizeof v.board - 1] = 0;
    if (ih.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID || strcmp(v.board, CONFIG_APP_BOARD_NAME) != 0 || v.plaque != PLAQUE) {
        snprintf(msg, msz, "firmware prévu pour %s avec plaque v%u, ce module est %s avec plaque v%d",
                 v.board, v.plaque, CONFIG_APP_BOARD_NAME, PLAQUE);
        return false;
    }
    return true;
}

/* ------------------------------------------------------------ last crash */

static crash_info_t s_crash;
static size_t s_crash_addr;

/* The report is an ELF core after a 12-byte header. It is read here with esp_flash_read():
 * esp_core_dump_get_summary() maps the partition, which fails above 16 MB on the P4. */
#define ELF_OFF 12
enum { NOTE_PRSTATUS = 1, NOTE_EXTRA = 677, NOTE_PANIC = 679, NOTE_INFO = 8266 };
#define PR_PID_OFF  24      /* task handle, in the status note of each task */
#define PR_REGS_OFF 72      /* first register: the program counter, on RISC-V and Xtensa */

typedef struct { uint32_t type, off, vaddr, paddr, filesz, memsz, flags, align; } phdr_t;

static bool rd(uint32_t off, void *buf, size_t len)
{
    return ELF_OFF + off + len <= s_crash.size && health_crash_read(ELF_OFF + off, buf, len) == ESP_OK;
}

static void rd_str(uint32_t off, size_t len, char *out, size_t outsz)
{
    if (len > outsz - 1) len = outsz - 1;
    if (!rd(off, out, len)) len = 0;
    out[len] = 0;
}

/* Content of the first note of a type (for NOTE_PRSTATUS: the one of task tcb), 0 if none. */
static uint32_t find_note(uint32_t phoff, int nph, uint32_t type, uint32_t tcb, uint32_t *len)
{
    phdr_t ph;
    for (int i = 0; i < nph; i++) {
        if (!rd(phoff + i * sizeof ph, &ph, sizeof ph)) return 0;
        if (ph.type != 4 /* PT_NOTE */) continue;
        for (uint32_t p = ph.off, n[3]; p + sizeof n < ph.off + ph.filesz && rd(p, n, sizeof n);
             p += sizeof n + ((n[0] + 3) & ~3u) + ((n[1] + 3) & ~3u)) {
            uint32_t data = p + sizeof n + ((n[0] + 3) & ~3u), pid;
            if (n[2] != type) continue;
            if (type == NOTE_PRSTATUS && (!rd(data + PR_PID_OFF, &pid, 4) || pid != tcb)) continue;
            *len = n[1];
            return data;
        }
    }
    return 0;
}

static void load_crash(void)
{
    size_t addr, size;
    if (esp_core_dump_image_check() != ESP_OK || esp_core_dump_image_get(&addr, &size) != ESP_OK) return;
    s_crash.present = true;
    s_crash.size = size;
    s_crash_addr = addr;

    uint32_t magic = 0, phoff = 0, len = 0, tcb = 0, d;
    uint16_t nph = 0;
    if (!rd(0, &magic, 4) || magic != 0x464c457f || !rd(28, &phoff, 4) || !rd(44, &nph, 2)) return;
    if ((d = find_note(phoff, nph, NOTE_PANIC, 0, &len))) rd_str(d, len, s_crash.reason, sizeof s_crash.reason);
    if ((d = find_note(phoff, nph, NOTE_INFO, 0, &len)) && len > 4) rd_str(d + 4, len - 4, s_crash.elf_sha, sizeof s_crash.elf_sha);
    if ((d = find_note(phoff, nph, NOTE_EXTRA, 0, &len)) && rd(d, &tcb, 4)) {
        if ((d = find_note(phoff, nph, NOTE_PRSTATUS, tcb, &len))) rd(d + PR_REGS_OFF, &s_crash.pc, 4);
        phdr_t ph;
        for (int i = 0; i < nph && rd(phoff + i * sizeof ph, &ph, sizeof ph); i++)
            if (ph.type == 1 /* PT_LOAD */ && ph.vaddr == tcb) {
                rd_str(ph.off + offsetof(StaticTask_t, ucDummy7), configMAX_TASK_NAME_LEN, s_crash.task, sizeof s_crash.task);
                break;
            }
    }
    ESP_LOGW(TAG, "crash report in flash: task %s, pc 0x%08lx, %s", s_crash.task, (unsigned long)s_crash.pc, s_crash.reason);
}

const crash_info_t *health_crash(void) { return &s_crash; }

esp_err_t health_crash_read(size_t off, void *buf, size_t len)
{
    if (!s_crash.present || off + len > s_crash.size) return ESP_ERR_INVALID_ARG;
    return esp_flash_read(NULL, buf, s_crash_addr + off, len);
}

esp_err_t health_crash_clear(void)
{
    esp_err_t err = esp_core_dump_image_erase();
    if (err == ESP_OK) memset(&s_crash, 0, sizeof s_crash);
    return err;
}

/* ------------------------------------------------------------ confirmation of a new firmware */

static char s_rolled_back[32];

const char *health_rolled_back(void) { return s_rolled_back[0] ? s_rolled_back : NULL; }

/* The web server must answer: it is what the next update goes through. */
static bool web_answers(void)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return false;
    struct timeval tv = {.tv_sec = 5};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(80), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    static const char req[] = "GET /api/live HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    char buf[16] = "";
    bool ok = connect(s, (struct sockaddr *)&a, sizeof a) == 0 && send(s, req, sizeof req - 1, 0) == sizeof req - 1 &&
              recv(s, buf, 12, MSG_WAITALL) == 12 && memcmp(buf, "HTTP/1.1 200", 12) == 0;
    close(s);
    return ok;
}

#define CHECK_S    5
#define GOOD_S     30       /* works for this long without interruption: confirmed */
#define DEADLINE_S 300      /* never happened: back to the previous firmware */

static void confirm_task(void *arg)
{
    (void)arg;
    ESP_LOGW(TAG, "new firmware: to be confirmed by %d s of working network and web server", GOOD_S);
    int good = 0;
    for (int t = 0; t < DEADLINE_S; t += CHECK_S) {
        vTaskDelay(pdMS_TO_TICKS(CHECK_S * 1000));
        good = net_is_up() && web_answers() ? good + CHECK_S : 0;
        if (good >= GOOD_S) {
            esp_ota_mark_app_valid_cancel_rollback();
            ESP_LOGI(TAG, "firmware confirmed");
            vTaskDelete(NULL);
        }
    }
    ESP_LOGE(TAG, "no working network or web server: back to the previous firmware");
    water_meter_save_now();
    esp_ota_mark_app_invalid_rollback_and_reboot();
    ESP_LOGE(TAG, "no previous firmware to go back to");
    vTaskDelete(NULL);
}

void health_start(void)
{
    load_crash();
    const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
    esp_app_desc_t d;
    if (bad && esp_ota_get_partition_description(bad, &d) == ESP_OK) strlcpy(s_rolled_back, d.version, sizeof s_rolled_back);
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY)
        xTaskCreatePinnedToCore(confirm_task, "confirm", 4096, NULL, 3, NULL, 0);
}
