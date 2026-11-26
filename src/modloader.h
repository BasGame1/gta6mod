#ifndef MODLOADER_H
#define MODLOADER_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

void log_init(void);
void log_line(const wchar_t *msg);
void log_close(void);

void hook_install(void);
void hook_remove(void);

#endif
