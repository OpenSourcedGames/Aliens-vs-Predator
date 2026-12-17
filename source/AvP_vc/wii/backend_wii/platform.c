#include "../avp_core/platform.h"

#include <stdarg.h>
#include <stdio.h>

#include <ogc/lwp_watchdog.h>
#include <ogc/system.h>

uint32_t avp_platform_milliseconds(void)
{
    return (uint32_t)ticks_to_millisecs(gettime());
}

void avp_report(const char *format, ...)
{
    char message[512];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(message, sizeof message, format, args);
    va_end(args);
    if (length >= 0)
        SYS_Report("%s", message);
}
