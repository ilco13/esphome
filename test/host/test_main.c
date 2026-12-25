#include "test.h"
int g_fail, g_checks;
int main(void)
{
    run_tic_tests();
    run_water_tests();
    run_sha_tests();
    run_temp_tests();
    run_guard_tests();
    run_resume_tests();
    printf("\n%d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
