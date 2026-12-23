#include "web_guard.h"
#include <string.h>
#include <strings.h>

void io_guard_reset(io_guard_t *g, int fd)
{
    memset(g, 0, sizeof *g);
    g->fd = fd;
}

bool io_guard_before(io_guard_t *g, int fd, int64_t now)
{
    if (g->fd != fd) io_guard_reset(g, fd);
    if (g->start_us == 0) g->start_us = g->last_end_us = now;       /* first call; long_ok may already be set */
    if (g->dead) return false;
    if (now - g->last_end_us > IO_GUARD_GAP_US) {
        g->start_us = now;
        g->blocked_us = 0;
        g->bytes = 0;
    }
    if (g->blocked_us >= IO_GUARD_BLOCKED_US || (!g->long_ok && now - g->start_us >= IO_GUARD_TOTAL_US)) {
        g->dead = true;
        return false;
    }
    return true;
}

void io_guard_after(io_guard_t *g, int64_t before, int64_t now, int n)
{
    g->last_end_us = now;
    g->blocked_us += now - before;
    if (n > 0) g->bytes += (uint32_t)n;
    if (g->bytes >= IO_GUARD_BYTES) {
        g->bytes = 0;
        g->blocked_us = 0;
    }
}

bool rate_take(rate_table_t *t, const uint8_t addr[16], int cost, int64_t now)
{
    rate_client_t *c = NULL, *oldest = &t->c[0];
    for (int i = 0; i < RATE_CLIENTS && !c; i++) {
        if (t->c[i].last_us && memcmp(t->c[i].addr, addr, 16) == 0) c = &t->c[i];
        else if (t->c[i].last_us < oldest->last_us) oldest = &t->c[i];
    }
    if (!c) {
        c = oldest;
        memcpy(c->addr, addr, 16);
        c->milli = RATE_BURST * 1000;
        c->last_us = now;
    }
    int64_t gain = (now - c->last_us) * RATE_PER_S / 1000;
    if (gain > 0) {             /* else keep last_us: the fraction is not lost */
        int64_t m = c->milli + gain;
        c->milli = m > RATE_BURST * 1000 ? RATE_BURST * 1000 : (int32_t)m;
        c->last_us = now;
    }
    if (c->milli < cost * 1000) return false;
    c->milli -= cost * 1000;
    return true;
}

bool web_same_origin(const char *origin, const char *host)
{
    const char *p = strstr(origin, "://");
    return p && host[0] && strcasecmp(p + 3, host) == 0;
}
