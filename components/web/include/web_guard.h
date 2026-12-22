#pragma once
/* Pure logic protecting the single-threaded web server (host tested). */
#include <stdbool.h>
#include <stdint.h>

/* One instance per direction. A client that sends (or reads) too slowly would
 * otherwise hold the server for everybody else. */
typedef struct {
    int fd;
    int64_t start_us, last_end_us, blocked_us;
    uint32_t bytes;
    bool long_ok;       /* authenticated long transfer: only the minimum rate applies */
    bool dead;          /* over the limit: everything fails until the socket is closed */
} io_guard_t;

#define IO_GUARD_GAP_US      100000LL       /* longer pause between two calls: new request */
#define IO_GUARD_BLOCKED_US  10000000LL     /* waiting allowed per IO_GUARD_BYTES */
#define IO_GUARD_BYTES       4096
#define IO_GUARD_TOTAL_US    20000000LL     /* whole request, unless long_ok */

void io_guard_reset(io_guard_t *g, int fd);
/* Before a socket call; false: give up on this client. */
bool io_guard_before(io_guard_t *g, int fd, int64_t now_us);
/* After it; n: bytes transferred, or <= 0. */
void io_guard_after(io_guard_t *g, int64_t before_us, int64_t now_us, int n);

/* "Origin" header of a browser against "Host": same site only. */
bool web_same_origin(const char *origin, const char *host);
