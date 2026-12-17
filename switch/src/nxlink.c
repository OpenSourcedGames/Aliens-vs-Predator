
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

/* [Claude 17/12/2026] Modo silencioso durante a jogatina. No teste de 17/12 o proprio log causava
 * engasgos de 100 a 250 ms: cada linha percorria o heap inteiro (mallinfo) e gravava no SD sem
 * buffer. Em silencio: sem mallinfo, gravacao em blocos (so as linhas "perf:" forcam a gravacao) e
 * os registros de sons e botoes sao suprimidos (avp_diag_verbose). */
static int g_quiet = 0;

void avp_diag_set_quiet(int quiet)
{
    g_quiet = quiet;
    if (g_diag)
        fflush(g_diag);
}

int avp_diag_verbose(void)
{
    return !g_quiet;
}

void avp_diag(const char *fmt, ...)
{
    if (g_diag == NULL)
        return;

    u64 ms = armTicksToNs(armGetSystemTick() - g_t0) / 1000000ULL;
    u64 used = 0, total = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

    if (g_quiet) {
        fprintf(g_diag, "[%7llu ms | proc %4llu/%4llu MB] ", (unsigned long long)ms,
                (unsigned long long)(used >> 20), (unsigned long long)(total >> 20));
    } else {
        struct mallinfo mi = mallinfo();
        unsigned long long heapSize = (unsigned long long)(fake_heap_end - fake_heap_start);
        fprintf(g_diag, "[%7llu ms | heap %4llu/%4llu MB | proc %4llu/%4llu MB] ", (unsigned long long)ms,
                (unsigned long long)(mi.uordblks >> 20), heapSize >> 20,
                (unsigned long long)(used >> 20), (unsigned long long)(total >> 20));
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_diag, fmt, ap);
    va_end(ap);
    fputc('\n', g_diag);
    if (!g_quiet || fmt[0] == 'p')
        fflush(g_diag);
}

int avp_switch_docked(void)
{
    return appletGetOperationMode() == AppletOperationMode_Console;
}

/* [Claude 17/12/2026] CPU a 1785 MHz durante carregamentos (recurso oficial do sistema, o mesmo dos
 * jogos comerciais). Esse modo baixa a GPU ao minimo, por isso so vale com a tela de carga parada. */
void avp_switch_cpu_boost(int on)
{
    static int current = -1;
    if (current == on)
        return;
    Result rc = appletSetCpuBoostMode(on ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal);
    avp_diag("cpu: impulso de carregamento %s (rc=0x%x)", on ? "ligado" : "desligado", rc);
    current = on;
}

unsigned avp_switch_buttons(void)
{
    static PadState pad;
    static int ready = 0;
    static const u64 map[16] = {
        HidNpadButton_A, HidNpadButton_B, HidNpadButton_X, HidNpadButton_Y,
        HidNpadButton_StickL, HidNpadButton_StickR, HidNpadButton_L, HidNpadButton_R,
        HidNpadButton_ZL, HidNpadButton_ZR, HidNpadButton_Plus, HidNpadButton_Minus,
        HidNpadButton_Left, HidNpadButton_Up, HidNpadButton_Right, HidNpadButton_Down,
    };
    if (!ready) {
        /* O SDL ja configurou a entrada; padInitializeAny junta o portatil e o controle 1..8. */
        padConfigureInput(8, HidNpadStyleSet_NpadStandard);
        padInitializeAny(&pad);
        ready = 1;
    }
    padUpdate(&pad);
    u64 held = padGetButtons(&pad);
    unsigned out = 0;
    for (unsigned i = 0; i < 16; i++)
        if (held & map[i])
            out |= 1u << i;
    return out;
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
            /* buffer de 64 KB; fora do modo silencioso cada linha ainda e gravada na hora */
            setvbuf(f, NULL, _IOFBF, 64 * 1024);
            return f;
        }
    }
    return NULL;
}

/* Em modo applet (Album) o heap da libc tem ~219 MB e o Mesa tira dele tambem a memoria da GPU.
 * Nos testes de 16/12/2026 o jogo ja ocupava 178 MB antes do menu e caiu em pontos diferentes a cada
 * carga de fase, derrubando o console. Aqui o jogo explica na tela como abrir em modo de titulo e sai.
 * Para testar mesmo assim (ex.: medir reducao de memoria), crie o arquivo vazio
 * sdmc:/switch/avp/permitir_applet */
static void refuse_applet_mode(void)
{
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    printf("\n\n  Aliens versus Predator Gold\n\n");
    printf("  O jogo foi aberto em MODO APPLET (pelo Album), que tem pouca memoria.\n");
    printf("  Nesse modo ele nao consegue carregar as fases e pode travar o console.\n\n");
    printf("  Como abrir corretamente (modo de titulo):\n");
    printf("   1. Volte ao menu HOME.\n");
    printf("   2. SEGURE o botao R e abra qualquer jogo instalado.\n");
    printf("   3. Continue segurando R ate aparecer o Homebrew Menu.\n");
    printf("   4. Abra o AvP Gold por ali.\n\n");
    printf("  Pressione + para sair.\n");
    consoleUpdate(NULL);

    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
}

void setup_nxlink(void)
{
    g_t0 = armGetSystemTick();

    /* Guarda o log da execucao anterior antes de criar o novo. */
    remove("sdmc:/switch/avp/avp_log_anterior.txt");
    rename("sdmc:/switch/avp/avp_log.txt", "sdmc:/switch/avp/avp_log_anterior.txt");

    socketInitializeDefault();
    if (nxlinkStdio() < 0) {
        /* Sem host nxlink: devolve a memoria dos sockets e manda o stderr para o arquivo. */
        socketExit();
        g_diag = open_log(stderr);
    } else {
        /* Com nxlink o stdout/stderr vao para o PC; o diagnostico continua tambem no arquivo. */
        g_diag = open_log(NULL);
    }

    avp_diag("AvP Gold Switch v0.1.0-beta - compilado em %s %s", __DATE__, __TIME__);
    AppletType at = appletGetAppletType();
    avp_diag("tipo de applet: %s", applet_type_name(at));
    avp_diag("heap da libc: %llu MB", (unsigned long long)((fake_heap_end - fake_heap_start) >> 20));

    if (at != AppletType_Application && at != AppletType_SystemApplication) {
        FILE *allow = fopen("sdmc:/switch/avp/permitir_applet", "r");
        if (allow != NULL) {
            fclose(allow);
            avp_diag("modo applet PERMITIDO pelo arquivo permitir_applet (teste de memoria)");
        } else {
            avp_diag("modo applet recusado: mostrando instrucoes e saindo");
            refuse_applet_mode();
            exit(EXIT_SUCCESS);
        }
    }
}
