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

/* 1 se o Switch esta no dock (TV), 0 no modo portatil. */
int avp_switch_docked(void);

#ifdef __cplusplus
}
#endif

#endif
