#ifndef _DEXIDE_H
#define _DEXIDE_H

#pragma once

#define DEXIDE_MAX_LINES    512
#define DEXIDE_MAX_LINE_LEN 255
#define DEXIDE_PATH_LEN     256

#include "../../libc/include/stdbase.h"

void dexide_run(int argc, char ** argv);

#endif
