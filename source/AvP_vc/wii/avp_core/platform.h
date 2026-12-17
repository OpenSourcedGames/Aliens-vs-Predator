#ifndef AVP_CORE_PLATFORM_H
#define AVP_CORE_PLATFORM_H

#include <stdint.h>

uint32_t avp_platform_milliseconds(void);
void avp_report(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif
