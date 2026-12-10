"""#704: a collected boss garage star turns red on the hub map (vanilla colour).

A boss check once removed the star; it now turns red like vanilla instead.

1. Cut the boss-garage case out of game/232/AH_Map.c (from the open state to
   the case's locked branch) and the icon colour pick out of the draw block,
   build both against stubs and check, with AP on and off: an open garage is
   AH_MAP_BOSS_ITEM_OPEN (blue/white flicker), a beaten one
   AH_MAP_BOSS_ITEM_COMPLETE (red), never AH_MAP_BOSS_ITEM_NONE (no star).
2. Check the source never sets the marker state to NONE for a beaten boss.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / 'game/232/AH_Map.c').read_text(encoding='utf-8')

a = src.index('\t\t\t\t\tb32 beaten;\n\t\t\t\t\tbossState = AH_MAP_BOSS_ITEM_OPEN;')
b = src.index('\t\t\t\telse\n\t\t\t\t\tbossState = AH_MAP_BOSS_ITEM_LOCKED;', a)
tail = src[a:b]

c = src.index('\t\t\t\tif (bossState != AH_MAP_BOSS_ITEM_COMPLETE)\n')
d = src.index('\n\t\t\t\t{', src.index('bossIconColor = AH_MAP_COLOR_COMPLETE;', c))
colour = src[c:d]

assert 'AH_MAP_BOSS_ITEM_NONE' not in tail, 'beaten boss star must not be removed'
assert 'bossIconColor = AH_MAP_COLOR_COMPLETE;' in colour

fixture = r'''
#include <stdio.h>
#define CTR_AP
typedef short s16;
typedef int b32;
enum { AH_MAP_BOSS_ITEM_NONE = -1, AH_MAP_BOSS_ITEM_LOCKED, AH_MAP_BOSS_ITEM_OPEN, AH_MAP_BOSS_ITEM_COMPLETE };
enum { CRASH_BLUE = 1, WHITE = 4, RED = 3, GRAY = 0x17 };
enum { AH_MAP_COLOR_COMPLETE = RED, AH_MAP_COLOR_FLASH_PRIMARY = CRASH_BLUE,
       AH_MAP_COLOR_FLASH_SECONDARY = WHITE, AH_MAP_COLOR_LOCKED = GRAY };
enum { N_SANITY_BEACH = 0x19, ADV_REWARD_FIRST_BOSS_KEY = 0x5e };
#define FPS_HALF(x) (x)
#define CHECK_ADV_BIT(rewards, bit) (((rewards)[(bit) >> 5] >> ((bit) & 0x1f)) & 1)
static int cfg_on, ap_beaten;
static struct { int timer; int levelID; } tracker;
static struct { unsigned rewards[8]; } progress;
#define GAME_TRACKER (&tracker)
#define GAME_ADV_PROGRESS progress
static int ctr_cfg_active(void) { return cfg_on; }
static int AP_BossMapStarBeaten(int hub) { (void)hub; return ap_beaten; }
static int fails;
static void expect(const char *name, int got, int want)
{
    if (got != want) { printf("FAIL %s: got %d want %d\n", name, got, want); fails++; }
}
/* the marker state the production case leaves for an open garage */
static int state(void)
{
    s16 bossState = AH_MAP_BOSS_ITEM_NONE;
    {
    TAIL
    return bossState;
}
/* the colour the production draw block picks */
static int colour_of(s16 bossState)
{
    s16 bossIconColor;
    COLOUR
    return bossIconColor;
}
'''
fixture = fixture.replace('TAIL', tail).replace('COLOUR', colour)
main = r'''
int main(void)
{
    int on, beaten, frame;
    for (on = 0; on <= 1; on++)
        for (beaten = 0; beaten <= 1; beaten++)
        {
            cfg_on = on;
            ap_beaten = beaten;
            for (frame = 0; frame < 8; frame++)
                progress.rewards[frame] = 0;
            tracker.levelID = N_SANITY_BEACH;
            if (beaten)
                progress.rewards[ADV_REWARD_FIRST_BOSS_KEY >> 5] |= 1u << (ADV_REWARD_FIRST_BOSS_KEY & 0x1f);
            expect("open garage state", state(), beaten ? AH_MAP_BOSS_ITEM_COMPLETE : AH_MAP_BOSS_ITEM_OPEN);
            for (frame = 0; frame < 4; frame++)
            {
                tracker.timer = frame;
                expect("star colour", colour_of(state()),
                       beaten ? RED : ((frame & 2) ? WHITE : CRASH_BLUE));
            }
        }
    expect("locked garage is grey", colour_of(AH_MAP_BOSS_ITEM_LOCKED), GRAY);
    puts(fails ? "FAIL boss garage star red" : "ok boss garage star red");
    return fails != 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / 'star.c').write_text(fixture + main, encoding='utf-8')
    subprocess.run(['cc', '-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                    str(path / 'star.c'), '-o', str(path / 'star')], check=True)
    subprocess.run([str(path / 'star')], check=True)
