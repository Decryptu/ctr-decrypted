"""#677: the credits survive a dancer birth that fails.

CS_Thread opcode 0x24 hands CS_Thread_Init's result to CS_Credits_NewDancer.
CS_Thread_Init returns NULL when the dancer's model is not in the loaded level
or a pool is full; retail then reads through address 0 without faulting, native
crashed (SEH 0xc0000005 at CS_Credits.c, the Cortex epilogue). This pins that
native keeps no dancer and the epilogue text still advances, and that the ghost
wait (opcode 0x25) treats no dancer as caught up instead of reading through it,
and that the ghost trail points its model headers into PSX space: creditsBSS is
a host global, and storing its address in a PSX pointer is fatal on native.
It cannot run the engine: the credits need a loaded level. The cause, the hub
hint hold skipping the credits level swap, is covered by
tools/test-hub-hint-hold.c. Run from the repository root.
"""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
credits = (root / "game/233/CS_Credits.c").read_text(encoding="utf-8")
thread = (root / "game/233/CS_Thread.c").read_text(encoding="utf-8")


def body(text, head):
    at = text.index(head)
    return text[at:text.index("\n}\n", at) + 3]


dancer = body(credits, "void CS_Credits_NewDancer(struct Thread *dancerTh, s16 dancerModelID)\n{")
ghosts = body(credits, "int CS_Credits_NewCreditGhosts(void)\n{")
tick = body(credits, "void CS_Credits_ThTick(void)\n{")

# NewDancer: the old dancer is still killed, a NULL thread leaves no dancer
# instance, the instance is only read from a live thread, native only.
guard = dancer.index("if (dancerTh == NULL)")
assert dancer.index("oldDancerThread->flags |= THREAD_FLAG_DEAD;") < guard
assert dancer.index("CS_CREDITS_DANCER_THREAD = dancerTh;") < guard
assert "#if defined(CTR_NATIVE)" in dancer[guard - 600:guard]
assert "CS_CREDITS_DANCER = NULL;" in dancer[guard:guard + 200]
deref = dancer.index("CS_CREDITS_DANCER = dancerTh->inst;")
assert guard < dancer.index("else", guard) < deref
assert dancer.count("dancerTh->") == 1
# The epilogue text is set after the guard, whatever the birth did.
text = dancer.index("creditsObj->epilogueTopString = CS_CREDITS_STRING(")
assert deref < text and dancer.index("creditsObj->countdown = CS_CREDITS_COUNTDOWN_FRAMES;") > deref
assert "creditsObj->epilogueNextString = CS_Credits_GetNextString(creditsObj->epilogueTopString);" in dancer[text:]

# Ghost wait: no dancer means the trail has caught up; checked before the read.
g = ghosts.index("if (CS_CREDITS_DANCER == NULL)")
assert "return 1;" in ghosts[g:g + 80]
assert g < ghosts.index("model = CS_CREDITS_DANCER->model;")
assert "#if defined(CTR_NATIVE)" in ghosts[:g]

# The credits tick already skips the ghost trail without a dancer.
assert "if (co->creditDanceInst != NULL)" in tick

# Opcode 0x24 still hands the birth to NewDancer (the guard lives there).
birth = "dancerThread = (struct Thread *)CS_Thread_Init(opcodeMeta->arg1.i, csThreadNames.s_g_dancer, initData, 0, 0);"
call = thread.index(birth)
assert "CS_Credits_NewDancer(dancerThread, (s32)(s16)opcodeMeta->arg1.i);" in thread[call:call + 300]
# Ghost trail: on native the model copies and headers come from PSX space.
animate = body(credits, "void CS_Credits_AnimateCreditGhost(struct Instance *dst, struct Instance *src, s16 index)\n{")
store = credits[credits.index("struct CsCreditsGhostStore"):credits.index("void CS_Credits_AnimateCreditGhost")]
assert "PsxSpace_Alloc(sizeof(*s_ghostStore))" in store
assert "#define CS_CREDITS_GHOST_HEADERS(index) (CS_Credits_GhostStore()->headers[index])" in store
assert "dst->model = CS_CREDITS_GHOST_MODEL(index);" in animate
assert "PSX_SET(dst->model->headers, CS_CREDITS_GHOST_HEADERS(index));" in animate
assert "creditsBSS" not in animate
print("PASS: credits dancer NULL guard production text")
