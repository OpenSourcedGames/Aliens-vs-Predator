#include "../backend_wii/memory_wii.h"

#include <gccore.h>
#include <stdint.h>
#include <stdlib.h>

static bool in_bank(const void *buffer, uintptr_t start, uintptr_t end)
{
    uintptr_t address = (uintptr_t)buffer;
    return address >= start && address < end;
}

int avp_run_memory_tests(void)
{
    const size_t mib = 1024 * 1024;
    size_t before = avp_memory_asset_used();
    void *runtime = malloc(64);
    void *first = avp_memory_asset_alloc(4 * mib);
    void *second = avp_memory_asset_alloc(mib);
    void *oversized = avp_memory_asset_alloc(2 * mib);
    bool ok = avp_memory_initialize() && in_bank(runtime, 0x80000000, 0x81800000) &&
              in_bank(first, 0x90000000, 0x94000000) && in_bank(second, 0x90000000, 0x94000000) &&
              ((uintptr_t)first % 32) == 0 && ((uintptr_t)second % 32) == 0 &&
              oversized == NULL && avp_memory_asset_alloc(0) == NULL &&
              avp_memory_asset_used() >= before + 5 * mib;
    free(runtime);
    avp_memory_asset_free(first);
    avp_memory_asset_free(second);
    avp_memory_asset_free(oversized);
    ok = ok && avp_memory_asset_used() == before;

    /* This fits only after the adjacent free blocks are merged. */
    void *merged = avp_memory_asset_alloc(5 * mib);
    ok = ok && merged != NULL;
    avp_memory_asset_free(merged);
    ok = ok && avp_memory_asset_used() == before;
    SYS_Report("AVP memoria: %s bancos, alinhamento, limite e recuperacao\n", ok ? "OK" : "FALHOU");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
