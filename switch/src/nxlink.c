
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <malloc.h>

#include "diag.h"

/* Limites do heap da libc, definidos pela libnx na inicializacao. */
extern char *fake_heap_start;
extern char *fake_heap_end;

/* [Claude 16/12/2026] Log de diagnostico no SD (ver diag.h).
 * Sem nxlink (o caso normal ao abrir pelo Homebrew Menu), o stderr inteiro do jogo tambem vai
 * para o arquivo, entao as mensagens existentes do codigo (OPENAL:, erros de carga) aparecem la. */

static FILE *g_diag = NULL;
static u64 g_t0 = 0;

static const char *applet_type_name(AppletType t)
{
    switch (t) {
    case AppletType_Application:       return "Application (modo de titulo: memoria completa)";
    case AppletType_SystemApplication: return "SystemApplication";
    case AppletType_LibraryApplet:     return "LibraryApplet (modo album/applet: MEMORIA LIMITADA)";
    case AppletType_SystemApplet:      return "SystemApplet";
    case AppletType_OverlayApplet:     return "OverlayApplet";
    default:                           return "desconhecido";
    }
}

void avp_diag(const char *fmt, ...)
{
    if (g_diag == NULL)
        return;

    u64 ms = armTicksToNs(armGetSystemTick() - g_t0) / 1000000ULL;
    u64 used = 0, total = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

    struct mallinfo mi = mallinfo();
    unsigned long long heapSize = (unsigned long long)(fake_heap_end - fake_heap_start);

    fprintf(g_diag, "[%7llu ms | heap %4llu/%4llu MB | proc %4llu/%4llu MB] ", (unsigned long long)ms,
            (unsigned long long)(mi.uordblks >> 20), heapSize >> 20,
            (unsigned long long)(used >> 20), (unsigned long long)(total >> 20));
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_diag, fmt, ap);
    va_end(ap);
    fputc('\n', g_diag);
    fflush(g_diag);
}

/* Chamado pelo operator new (diag_new.cpp) quando a alocacao falha. */
void avp_diag_out_of_memory(const char *what, size_t bytes)
{
    struct mallinfo mi = mallinfo();
    avp_diag("SEM MEMORIA: %s de %zu bytes (%zu MB) falhou; heap em uso %zu MB, livre no heap %zu MB",
             what, bytes, bytes >> 20, (size_t)mi.uordblks >> 20, (size_t)mi.fordblks >> 20);
    avp_diag("encerrando de forma limpa (sem abort) para nao derrubar o console");
    exit(EXIT_FAILURE);
}

static FILE *open_log(FILE *reuse)
{
    static const char *paths[] = { "sdmc:/switch/avp/avp_log.txt", "sdmc:/avp_log.txt" };
    for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        FILE *f = reuse ? freopen(paths[i], "w", reuse) : fopen(paths[i], "w");
        if (f != NULL) {
            setvbuf(f, NULL, _IONBF, 0);
            return f;
        }
    }
    return NULL;
}

void setup_nxlink(void)
{
    g_t0 = armGetSystemTick();

    socketInitializeDefault();
    if (nxlinkStdio() < 0) {
        /* Sem host nxlink: devolve a memoria dos sockets e manda o stderr para o arquivo. */
        socketExit();
        g_diag = open_log(stderr);
    } else {
        /* Com nxlink o stdout/stderr vao para o PC; o diagnostico continua tambem no arquivo. */
        g_diag = open_log(NULL);
    }

    avp_diag("AvP Switch - build de diagnostico %s %s", __DATE__, __TIME__);
    avp_diag("tipo de applet: %s", applet_type_name(appletGetAppletType()));
    avp_diag("heap da libc: %llu MB", (unsigned long long)((fake_heap_end - fake_heap_start) >> 20));
}
