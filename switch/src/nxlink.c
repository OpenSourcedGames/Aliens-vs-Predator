
#include <switch.h>
#include <stdio.h>
#include <stdarg.h>

#include "diag.h"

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

    fprintf(g_diag, "[%7llu ms | mem %4llu/%4llu MB] ", (unsigned long long)ms,
            (unsigned long long)(used >> 20), (unsigned long long)(total >> 20));
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_diag, fmt, ap);
    va_end(ap);
    fputc('\n', g_diag);
    fflush(g_diag);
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
}
