#include "memory_wii.h"

#include <gccore.h>
#include <inttypes.h>
#include <malloc.h>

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
    if (trace != NULL && heap.uordblks > trace->peak)
        trace->peak = heap.uordblks;
    SYS_Report("AVP memoria: ciclo %u %s mem1=%zu mem2=%zu heap_ativo=%zu heap_livre=%zu\n",
               trace != NULL ? trace->cycle : 0, stage, mem1, mem2, heap.uordblks, heap.fordblks);
    return heap.uordblks;
}

void avp_memory_finish(AvpMemoryTrace *trace)
{
    size_t live = avp_memory_report("descarregada", trace);
    SYS_Report("AVP memoria: ciclo %u pico_amostrado=%zu saldo=%" PRId64 "\n",
               trace->cycle, trace->peak, (int64_t)live - (int64_t)trace->baseline);
}
