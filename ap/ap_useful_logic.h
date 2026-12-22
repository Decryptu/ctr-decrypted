#ifndef AP_USEFUL_LOGIC_H
#define AP_USEFUL_LOGIC_H

#include <string.h>

#define AP_USEFUL_ROW_CAP 32
#define AP_USEFUL_ROW_BYTES 320

static unsigned AP_UsefulPendingMask(unsigned received, unsigned applied)
{
	return (received & ~applied) & 7u;
}

static unsigned AP_UsefulReceiveBit(unsigned received, int effect)
{
	if (effect < 0 || effect >= 3)
		return received & 7u;
	return (received | (1u << effect)) & 7u;
}

// Add a row to the last cap rows. Rows are stored oldest first, so a full table
// loses its oldest: dropping a recent room would grant its effects again.
static int AP_UsefulRowPush(char (*rows)[AP_USEFUL_ROW_BYTES], int count, int cap, const char *row)
{
	const size_t length = strlen(row);
	if (cap <= 0 || length >= AP_USEFUL_ROW_BYTES)
		return count;
	if (count >= cap)
	{
		memmove(rows[0], rows[1], (size_t)(cap - 1) * AP_USEFUL_ROW_BYTES);
		count = cap - 1;
	}
	memcpy(rows[count], row, length + 1);
	return count + 1;
}

#endif
