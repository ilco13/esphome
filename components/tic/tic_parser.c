#include "tic_parser.h"
#include <string.h>
#include <stdlib.h>

#define STX 0x02
#define ETX 0x03
#define EOT 0x04
#define LF  0x0A
#define CR  0x0D

const char *const tic_index_labels[TIC_IDX_COUNT] = {
    "BASE", "HCHC", "HCHP", "EJPHN", "EJPHPM",
    "BBRHCJB", "BBRHPJB", "BBRHCJW", "BBRHPJW", "BBRHCJR", "BBRHPJR",
};

void tic_parser_init(tic_parser_t *p, tic_frame_cb_t cb, void *ctx)
{
    memset(p, 0, sizeof(*p));
    p->cb = cb;
    p->cb_ctx = ctx;
}

static bool all_digits(const char *s)
{
    if (!*s) return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return false;
    }
    return true;
}

bool tic_group_check(const char *g, size_t len, char *label, size_t lsz, char *value, size_t vsz)
{
    /* minimum: "L V C" -> 5 chars, with separator before checksum */
    if (len < 5 || g[len - 2] != ' ') return false;
    const char *sp = memchr(g, ' ', len);
    if (!sp || sp == g) return false;
    size_t llen = (size_t)(sp - g);
    size_t vstart = llen + 1;
    size_t vend = len - 2;              /* index of the SP before checksum */
    if (vend < vstart) return false;
    size_t vlen = vend - vstart;
    if (llen >= lsz || vlen >= vsz) return false;

    unsigned sum = 0;
    for (size_t i = 0; i < vend; i++) {
        unsigned char c = (unsigned char)g[i];
        if (c < 0x20 || c > 0x7E) return false;
        sum += c;
    }
    char cs = (char)((sum & 0x3F) + 0x20);
    if (cs != g[len - 1]) return false;

    memcpy(label, g, llen);
    label[llen] = 0;
    memcpy(value, g + vstart, vlen);
    value[vlen] = 0;
    return true;
}

static void copy_str(char *dst, size_t dsz, const char *src)
{
    size_t i = 0;
    for (; i + 1 < dsz && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

static bool apply_group(tic_data_t *d, const char *label, const char *value)
{
    for (int i = 0; i < TIC_IDX_COUNT; i++) {
        if (strcmp(label, tic_index_labels[i]) == 0) {
            if (!all_digits(value)) return false;
            d->index[i] = (uint32_t)strtoul(value, NULL, 10);
            d->index_present |= (uint16_t)(1u << i);
            return true;
        }
    }
    /* numeric fields */
    struct { const char *l; uint16_t *p16; uint32_t *p32; } nums[] = {
        {"ISOUSC", &d->isousc, NULL},
        {"IINST", &d->iinst[0], NULL},
        {"IINST1", &d->iinst[0], NULL},
        {"IINST2", &d->iinst[1], NULL},
        {"IINST3", &d->iinst[2], NULL},
        {"IMAX", &d->imax[0], NULL},
        {"IMAX1", &d->imax[0], NULL},
        {"IMAX2", &d->imax[1], NULL},
        {"IMAX3", &d->imax[2], NULL},
        {"ADPS", &d->adps, NULL},
        {"ADIR1", &d->adir[0], NULL},
        {"ADIR2", &d->adir[1], NULL},
        {"ADIR3", &d->adir[2], NULL},
        {"PAPP", NULL, &d->papp},
        {"PMAX", NULL, &d->pmax},
    };
    for (size_t i = 0; i < sizeof(nums) / sizeof(nums[0]); i++) {
        if (strcmp(label, nums[i].l) == 0) {
            if (!all_digits(value)) return false;
            unsigned long v = strtoul(value, NULL, 10);
            if (nums[i].p16) *nums[i].p16 = (uint16_t)v;
            else *nums[i].p32 = (uint32_t)v;
            if (label[0] == 'I' && label[strlen(label) - 1] >= '1' && label[strlen(label) - 1] <= '3') {
                d->triphase = true;
            }
            return true;
        }
    }
    if (strcmp(label, "ADCO") == 0) { copy_str(d->adco, sizeof d->adco, value); return true; }
    if (strcmp(label, "OPTARIF") == 0) { copy_str(d->optarif, sizeof d->optarif, value); return true; }
    if (strcmp(label, "PTEC") == 0) { copy_str(d->ptec, sizeof d->ptec, value); return true; }
    if (strcmp(label, "DEMAIN") == 0) { copy_str(d->demain, sizeof d->demain, value); return true; }
    if (strcmp(label, "PPOT") == 0) { copy_str(d->ppot, sizeof d->ppot, value); return true; }
    if (strcmp(label, "MOTDETAT") == 0) { copy_str(d->motdetat, sizeof d->motdetat, value); return true; }
    if (strcmp(label, "HHPHC") == 0) { d->hhphc = value[0]; return true; }
    /* unknown label with valid checksum: ignore but count as good */
    return true;
}

static void end_group(tic_parser_t *p)
{
    char label[16], value[48];
    if (tic_group_check(p->group, p->glen, label, sizeof label, value, sizeof value) &&
        apply_group(&p->work, label, value)) {
        p->stats.groups_ok++;
        p->frame_good_groups++;
    } else {
        p->stats.groups_bad++;
        p->frame_bad_groups++;
    }
}

void tic_parser_feed(tic_parser_t *p, const uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        uint8_t c = buf[i] & 0x7F;  /* 7 data bits */
        switch (c) {
        case STX:
            if (p->in_frame) p->stats.frames_aborted++;
            p->in_frame = true;
            p->in_group = false;
            p->frame_bad_groups = p->frame_good_groups = 0;
            p->work = p->data;      /* short frames (ADIRx) only update some fields */
            p->work.adps = 0;       /* alert fields are only valid while transmitted */
            memset(p->work.adir, 0, sizeof p->work.adir);
            break;
        case EOT:
            if (p->in_frame) p->stats.frames_aborted++;
            p->in_frame = p->in_group = false;
            break;
        case ETX:
            if (!p->in_frame) break;
            if (p->in_group) {          /* group without CR: broken */
                p->stats.groups_bad++;
                p->frame_bad_groups++;
            }
            p->in_frame = p->in_group = false;
            if (p->frame_good_groups == 0) {
                p->stats.frames_bad++;
                break;
            }
            /* commit: groups that failed their checksum were not applied */
            p->data = p->work;
            if (p->frame_bad_groups) p->stats.frames_bad++;
            else p->stats.frames_ok++;
            if (p->cb) p->cb(&p->data, p->frame_bad_groups == 0, p->cb_ctx);
            break;
        case LF:
            if (!p->in_frame) break;
            if (p->in_group) {          /* previous group lost its CR */
                p->stats.groups_bad++;
                p->frame_bad_groups++;
            }
            p->in_group = true;
            p->glen = 0;
            break;
        case CR:
            if (p->in_frame && p->in_group) end_group(p);
            p->in_group = false;
            break;
        default:
            if (!p->in_group) break;
            if (p->glen < sizeof(p->group) - 1) {
                p->group[p->glen++] = (char)c;
            } else {                    /* overlong: garbage */
                p->in_group = false;
                p->stats.groups_bad++;
                p->frame_bad_groups++;
            }
            break;
        }
    }
}

uint64_t tic_total_wh(const tic_data_t *d)
{
    uint64_t t = 0;
    for (int i = 0; i < TIC_IDX_COUNT; i++) {
        if (d->index_present & (1u << i)) t += d->index[i];
    }
    return t;
}

int tic_current_index(const tic_data_t *d)
{
    static const struct { const char *ptec; int idx; } map[] = {
        {"TH..", TIC_IDX_BASE}, {"HC..", TIC_IDX_HCHC}, {"HP..", TIC_IDX_HCHP},
        {"HN..", TIC_IDX_EJPHN}, {"PM..", TIC_IDX_EJPHPM},
        {"HCJB", TIC_IDX_BBRHCJB}, {"HPJB", TIC_IDX_BBRHPJB},
        {"HCJW", TIC_IDX_BBRHCJW}, {"HPJW", TIC_IDX_BBRHPJW},
        {"HCJR", TIC_IDX_BBRHCJR}, {"HPJR", TIC_IDX_BBRHPJR},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strncmp(d->ptec, map[i].ptec, 4) == 0) return map[i].idx;
    }
    return -1;
}

bool tic_indexes_plausible(const tic_data_t *ref, const tic_data_t *cur, uint32_t dt_ms)
{
    uint32_t amps = cur->isousc ? cur->isousc : (ref->isousc ? ref->isousc : 90);
    double max_w = (double)amps * 230.0 * (cur->triphase ? 3.0 : 1.0) * 1.5;
    double allowed = max_w * (double)dt_ms / 3600000.0 + 50.0;   /* Wh */
    for (int i = 0; i < TIC_IDX_COUNT; i++) {
        uint16_t bit = (uint16_t)(1u << i);
        if (!(ref->index_present & bit) || !(cur->index_present & bit)) continue;
        if (cur->index[i] < ref->index[i]) return false;
        if ((double)(cur->index[i] - ref->index[i]) > allowed) return false;
    }
    return true;
}
