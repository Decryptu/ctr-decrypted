#include <assert.h>
#include <stdio.h>

#include "ap/ap_useful_logic.h"

int main(void)
{
	unsigned received = 0;
	received = AP_UsefulReceiveBit(received, 0);
	received = AP_UsefulReceiveBit(received, 2);
	assert(received == 5u);
	assert(AP_UsefulReceiveBit(received, 2) == 5u);
	assert(AP_UsefulReceiveBit(received, -1) == 5u);
	assert(AP_UsefulPendingMask(received, 0) == 5u);
	assert(AP_UsefulPendingMask(received, 1) == 4u);
	assert(AP_UsefulPendingMask(received, 7) == 0u);
	assert(AP_UsefulPendingMask(0xffu, 0) == 7u);
	// A full table drops its oldest room, never the most recent ones.
	{
		char rows[3][AP_USEFUL_ROW_BYTES];
		int count = 0;
		count = AP_UsefulRowPush(rows, count, 3, "a\n");
		count = AP_UsefulRowPush(rows, count, 3, "b\n");
		count = AP_UsefulRowPush(rows, count, 3, "c\n");
		count = AP_UsefulRowPush(rows, count, 3, "d\n");
		assert(count == 3);
		assert(!strcmp(rows[0], "b\n") && !strcmp(rows[1], "c\n") && !strcmp(rows[2], "d\n"));
	}
	puts("H-dossier useful grants: PASS");
	return 0;
}
