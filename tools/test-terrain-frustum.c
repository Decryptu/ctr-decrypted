// cc -m32 -std=gnu99 -O2 -DCTR_NATIVE -DCTR_AP -DBUILD=926 -I include -I .
// -ffunction-sections -fdata-sections -Wl,--gc-sections
// tools/test-terrain-frustum.c platform/native_inline_c.c -lm -o /tmp/test-terrain-frustum
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../game/RenderLevel/RenderLists.c"
#include "../platform/native_gte_core.c"

int AP_TrapMirrorCullFlip(void) { return 0; }
int gNativePgxpMode = 0;
int NativePgxp_IsActive(void) { return 0; }
int NativePgxp_IsFull(void) { return 0; }
void NativePgxp_GteProject(float x, float y, float w, u32 value) { (void)x; (void)y; (void)w; (void)value; }
void NativePgxp_GteProjectTexture(u32 value, float w) { (void)value; (void)w; }
void NativePgxp_GteWriteSXY(int reg, u32 value) { (void)reg; (void)value; }
void NativePgxp_GteReadSXY(int reg, u32 value) { (void)reg; (void)value; }
int NativePgxp_GteNclip(u32 sxy0, u32 sxy1, u32 sxy2, s64 *out) { (void)sxy0; (void)sxy1; (void)sxy2; (void)out; return 0; }
void NativePgxp_GteInvalidateInput(int reg) { (void)reg; }
int NativePgxp_GteGetInput(int slot, s16 vx, s16 vy, s16 vz, double *out) { (void)slot; (void)vx; (void)vy; (void)vz; (void)out; return 0; }
void NativePgxp_GteSetMvmvaResult(const double *precise, s16 ir1, s16 ir2, s16 ir3) { (void)precise; (void)ir1; (void)ir2; (void)ir3; }
int NativePgxp_GteGetTranslation(const s32 t[3], double out[3]) { (void)t; (void)out; return 0; }
void NativePgxp_Transform(const double *r, const double *t, const double *in, double *out) { (void)r; (void)t; (void)in; (void)out; }
int NativePgxp_GteGetView(double *r, double *t, double *h) { (void)r; (void)t; (void)h; return 0; }
int NativePgxp_ViewLookup(const u32 words[5], const s32 t[3], double rot[9], double trans[3]) { (void)words; (void)t; (void)rot; (void)trans; return 0; }

static unsigned seed = 0x124891;
static unsigned sample(void)
{
	seed = 1664525u * seed + 1013904223u;
	return seed;
}

// Original four-plane test through the production GTE.
static int reference(const struct PushBuffer *pb, const struct BoundingBox *box)
{
	if (!pb) return 1;
	for (int i = 0; i < 4; ++i)
	{
		s16 point[3];
		RenderLists_SelectBoxCorner(box, pb->RenderListJmpIndex[i] & 7, point);
		if (RenderLists_FrustumRejectsCorner(&pb->frustumPlanes[i], point))
			return 0;
	}
	return 1;
}

static int cases;
static void check(struct PushBuffer *pb, struct BoundingBox *box)
{
	for (int i = 0; i < 32; ++i)
	{
		gteRegs.CP2C.p[i].d = sample();
		gteRegs.CP2D.p[i].d = sample();
	}
	GTERegisters before = gteRegs;
	int expected = reference(pb, box);
	GTERegisters after = gteRegs;
	s64 mac3 = m_mac3;
	gteRegs = before;
	if (RenderLists_BoxPassesFrustum(pb, box) != expected ||
	    memcmp(&gteRegs, &after, sizeof gteRegs) || m_mac3 != mac3)
	{
		fprintf(stderr, "frustum mismatch at %d\n", cases);
		exit(1);
	}
	++cases;
}

static void bench(void)
{
	struct PushBuffer pb = {0};
	struct BoundingBox boxes[1024];
	for (int i = 0; i < 4; ++i)
	{
		pb.RenderListJmpIndex[i] = i;
		pb.frustumPlanes[i].halfDistance = 4000;
		pb.frustumPlanes[i].normal.x = (i & 1) ? 4096 : -4096;
		pb.frustumPlanes[i].normal.y = (i & 2) ? 4096 : -4096;
	}
	for (int i = 0; i < 1024; ++i)
	{
		boxes[i].min.x = (int)(sample() >> 18) - 8192;
		boxes[i].min.y = (int)(sample() >> 18) - 8192;
		boxes[i].min.z = 0;
		boxes[i].max = boxes[i].min;
		boxes[i].max.x += 512;
		boxes[i].max.y += 512;
	}
	for (int run = 0; run < 6; ++run)
	{
		int count = 0;
		clock_t start = clock();
		for (int i = 0; i < 1024 * 512; ++i)
			count += run % 2 ? RenderLists_BoxPassesFrustum(&pb, &boxes[i & 1023]) :
			                   reference(&pb, &boxes[i & 1023]);
		printf("%s %d visible %.3f us per 1024 boxes\n", run % 2 ? "new" : "old", count,
		       1e6 * (clock() - start) / CLOCKS_PER_SEC / 512);
	}
}

int main(int argc, char **argv)
{
	struct PushBuffer pb = {0};
	struct BoundingBox box = {0};
	check(NULL, &box);
	for (int i = 0; i < 4; ++i)
	{
		pb.frustumPlanes[i].normal.x = 1;
		for (int x = 4094; x <= 4097; ++x)
		{
			box.max.x = x;
			check(&pb, &box);
		}
		pb.frustumPlanes[i].normal.x = 0;
	}
	for (int n = 0; n < 65536; ++n)
	{
		for (int i = 0; i < 4; ++i)
		{
			pb.RenderListJmpIndex[i] = (n >> (3*i)) & 7;
			pb.frustumPlanes[i].normal.x = sample() >> 16;
			pb.frustumPlanes[i].normal.y = sample() >> 16;
			pb.frustumPlanes[i].normal.z = sample() >> 16;
			pb.frustumPlanes[i].halfDistance = sample() >> 16;
		}
		box.min.x = sample() >> 16;
		box.min.y = sample() >> 16;
		box.min.z = sample() >> 16;
		box.max.x = sample() >> 16;
		box.max.y = sample() >> 16;
		box.max.z = sample() >> 16;
		check(&pb, &box);
	}
	printf("PASS %d frustum and GTE state comparisons\n", cases);
	if (argc == 2 && !strcmp(argv[1], "--bench")) bench();
	return 0;
}
