#pragma once

#include <cstddef>
#include <switch.h>

Result esInitialize(void);
void esExit(void);
Result esImportTicket(const void* tikBuf, size_t tikSize, const void* certBuf, size_t certSize);
