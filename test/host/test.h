#pragma once
#include <stdio.h>
extern int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; \
    fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { g_checks++; long long _a = (long long)(a), _b = (long long)(b); \
    if (_a != _b) { g_fail++; fprintf(stderr, "  FAIL %s:%d: %s == %s (%lld != %lld)\n", \
    __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define RUN(t) do { printf("- %s\n", #t); t(); } while (0)
void run_tic_tests(void);
void run_water_tests(void);
void run_sha_tests(void);
void run_temp_tests(void);
void run_guard_tests(void);
void run_resume_tests(void);
