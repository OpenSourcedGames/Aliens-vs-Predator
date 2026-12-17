#include "memory_wii.h"

#include <gccore.h>
#include <inttypes.h>
#include <malloc.h>
#include <ogc/lwp_heap.h>

enum {
    ASSET_POOL_BYTES = 6 * 1024 * 1024,
    ASSET_ALIGNMENT = 32
};

/* Keep the standard heap and real-time data in MEM1. */
u32 MALLOC_MEM2 = 0;

static heap_cntrl asset_heap;
static bool asset_ready;

bool avp_memory_initialize(void)
{
    if (asset_ready)
        return true;
    uintptr_t low = (uintptr_t)SYS_GetArena2Lo();
    uintptr_t high = (uintptr_t)SYS_GetArena2Hi() & ~(uintptr_t)(ASSET_ALIGNMENT - 1);
    if (high < low || high - low < ASSET_POOL_BYTES)
        return false;

    /* Reserve from the high end so allocations from Arena2Lo can coexist. */
    void *start = (void *)(high - ASSET_POOL_BYTES);
    if (__lwp_heap_init(&asset_heap, start, ASSET_POOL_BYTES, ASSET_ALIGNMENT) == 0)
        return false;
    SYS_SetArena2Hi(start);
    asset_ready = true;
    SYS_Report("AVP memoria: pool ativos MEM2 %p..%p, %u bytes\n",
               start, (void *)high, ASSET_POOL_BYTES);
    return true;
}

void *avp_memory_asset_alloc(size_t size)
{
    if (!asset_ready || size == 0 || size >= ASSET_POOL_BYTES)
        return NULL;
    return __lwp_heap_allocate(&asset_heap, size);
}

void avp_memory_asset_free(void *buffer)
{
    if (buffer != NULL && !__lwp_heap_free(&asset_heap, buffer))
        SYS_Report("AVP memoria: falha ao liberar ativo %p\n", buffer);
}

size_t avp_memory_asset_used(void)
{
    heap_iblock info = {0};
    if (asset_ready)
        __lwp_heap_getinfo(&asset_heap, &info);
    return info.used_size;
}

static size_t arena_space(const void *low, const void *high)
{
    uintptr_t start = (uintptr_t)low, end = (uintptr_t)high;
    return end > start ? end - start : 0;
}

size_t avp_memory_report(const char *stage, AvpMemoryTrace *trace)
{
    struct mallinfo heap = mallinfo();
    size_t mem1 = arena_space(SYS_GetArena1Lo(), SYS_GetArena1Hi());
    size_t mem2 = arena_space(SYS_GetArena2Lo(), SYS_GetArena2Hi());
    size_t assets = avp_memory_asset_used();
    if (trace != NULL) {
        if (heap.uordblks > trace->peak)
            trace->peak = heap.uordblks;
        if (assets > trace->asset_peak)
            trace->asset_peak = assets;
    }
    SYS_Report("AVP memoria: ciclo %u %s mem1=%zu mem2=%zu heap_ativo=%zu heap_livre=%zu\n",
               trace != NULL ? trace->cycle : 0, stage, mem1, mem2, heap.uordblks, heap.fordblks);
    SYS_Report("AVP memoria: ciclo %u %s ativos_mem2=%zu\n",
               trace != NULL ? trace->cycle : 0, stage, assets);
    return heap.uordblks;
}

void avp_memory_finish(AvpMemoryTrace *trace)
{
    size_t live = avp_memory_report("descarregada", trace);
    SYS_Report("AVP memoria: ciclo %u pico_amostrado=%zu saldo=%" PRId64 "\n",
               trace->cycle, trace->peak, (int64_t)live - (int64_t)trace->baseline);
    SYS_Report("AVP memoria: ciclo %u pico_ativos_mem2=%zu saldo_ativos_mem2=%" PRId64 "\n",
               trace->cycle, trace->asset_peak,
               (int64_t)avp_memory_asset_used() - (int64_t)trace->asset_baseline);
}
