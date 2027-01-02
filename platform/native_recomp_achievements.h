#ifndef CTR_NATIVE_RECOMP_ACHIEVEMENTS_H
#define CTR_NATIVE_RECOMP_ACHIEVEMENTS_H

struct GameTracker;

void NativeRecompAch_Init(void);
void NativeRecompAch_Shutdown(void);
void NativeRecompAch_Frame(struct GameTracker *gGT);
void NativeRecompAch_OnSaveLoaded(void);
void NativeRecompAch_Casual(const char *reason);

#endif
