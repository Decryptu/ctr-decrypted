// cc -m32 -std=gnu11 -DCTR_NATIVE -I include -I . -ffunction-sections -fdata-sections -Wl,--gc-sections tools/test-native-lap-times.c -o /tmp/test-native-lap-times
#include <assert.h>
#include "game/UI/UI_Reward.c"

struct sData sdata_static;

int main(void)
{
	const s32 second = 960;
	UI_LapTime_Reset();
	UI_SaveLapTime(0, 25 * second, 1);
	UI_SaveLapTime(1, 26 * second, 1);
	UI_SaveLapTime(6, 14 * second, 0);
	UI_SaveLapTime(7, 17 * second, 0);
	UI_SaveLapTime(8, 18 * second, 0);
	UI_SaveLapTime(8, 33 * second, 7);

	assert(UI_LapTime_Get(6, 0) == 14 * second);
	assert(UI_LapTime_Get(7, 0) == 17 * second);
	assert(UI_LapTime_Get(8, 0) == 18 * second);
	assert(UI_LapTime_Get(8, 7) == 33 * second);
	assert(GAME_LAP_SECOND_UNITS[6] == 4);
	assert(GAME_LAP_SECOND_TENS[7] == 2 && GAME_LAP_SECOND_UNITS[7] == 5);
	assert(GAME_LAP_SECOND_TENS[8] == 2 && GAME_LAP_SECOND_UNITS[8] == 6);

	UI_LapTime_Reset();
	assert(UI_LapTime_Get(8, 0) == 0 && UI_LapTime_Get(8, 7) == 0);
	return 0;
}
