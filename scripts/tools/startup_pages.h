// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <sys/types.h>

// Read the pages in LIST ahead, BUDGET bytes at most. Returns the bytes asked for, or -1 without a usable list.
// Asks for a new list (see pages_record) when this start finds little of ROOTS in memory and the list is missing or old.
off_t pages_read(const char *list, off_t budget, char **roots);
// Write the pages of the files below ROOTS that are in memory now to LIST, if the last pages_read asked for it.
int pages_record(const char *list, char **roots);
