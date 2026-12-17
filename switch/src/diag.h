/* [Claude 16/12/2026] Diagnostico do port Switch: log sem buffer no cartao SD.
 *
 * Arquivo: sdmc:/switch/avp/avp_log.txt (ou sdmc:/avp_log.txt se a pasta nao existir).
 * Cada linha traz o tempo desde o inicio e a memoria usada/total do processo, para que a
 * ultima linha antes de um travamento mostre onde parou e se a memoria estava no limite.
 */
#ifndef AVP_DIAG_H
#define AVP_DIAG_H

#ifdef __cplusplus
extern "C" {
#endif

void avp_diag(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Modo silencioso durante a jogatina: sem varrer o heap, gravacao em blocos. */
void avp_diag_set_quiet(int quiet);
/* 0 no modo silencioso: use para pular registros frequentes (sons, botoes). */
int avp_diag_verbose(void);

/* 1 se o Switch esta no dock (TV), 0 no modo portatil. */
int avp_switch_docked(void);

/* Botoes de todos os controles conectados, lidos pela libnx. Bit 0=A 1=B 2=X 3=Y 4=L3 5=R3
 * 6=L 7=R 8=ZL 9=ZR 10=+ 11=- 12=esquerda 13=cima 14=direita 15=baixo (direcional). */
unsigned avp_switch_buttons(void);

/* CPU a 1785 MHz durante carregamentos (abaixa a GPU: so com a tela de carga parada). */
void avp_switch_cpu_boost(int on);

#ifdef __cplusplus
}
#endif

#endif
