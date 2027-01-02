#include "native_recomp_achievements.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef HANDLE NativeRlConn;
#define NATIVE_RL_NO_CONN INVALID_HANDLE_VALUE
#else
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
typedef int NativeRlConn;
#define NATIVE_RL_NO_CONN (-1)
#endif

#define NATIVE_RL_SDK_VERSION 1
#define NATIVE_RL_QUEUE_MAX 512
#define NATIVE_RL_RETRY_MS 2000

enum
{
	CTR_ACH_FIRST_TROPHY = 0,
	CTR_ACH_BOSS_RIPPER_ROO,
	CTR_ACH_BOSS_PAPU_PAPU,
	CTR_ACH_BOSS_KOMODO_JOE,
	CTR_ACH_BOSS_PINSTRIPE,
	CTR_ACH_ALL_TROPHIES,
	CTR_ACH_BEAT_OXIDE_1,
	CTR_ACH_BEAT_OXIDE_2,
	CTR_ACH_FIRST_CTR_TOKEN,
	CTR_ACH_ALL_CTR_TOKENS,
	CTR_ACH_FIRST_PURPLE_TOKEN,
	CTR_ACH_ALL_PURPLE_TOKENS,
	CTR_ACH_FIRST_GEM,
	CTR_ACH_ALL_GEMS,
	CTR_ACH_FIRST_RELIC,
	CTR_ACH_TEN_RELICS,
	CTR_ACH_ALL_SAPPHIRE_RELICS,
	CTR_ACH_FIRST_GOLD_RELIC,
	CTR_ACH_ALL_GOLD_RELICS,
	CTR_ACH_FIRST_PLATINUM_RELIC,
	CTR_ACH_ALL_PLATINUM_RELICS,
	CTR_ACH_NTROPY_FIRST,
	CTR_ACH_NTROPY_ALL,
	CTR_ACH_OXIDE_GHOST_FIRST,
	CTR_ACH_OXIDE_GHOST_ALL,
	CTR_ACH_SCRAPBOOK_UNLOCKED,
	CTR_ACH_COUNT
};

static const char *const kCtrAchEvents[CTR_ACH_COUNT] = {
	"first_trophy",
	"boss_ripper_roo",
	"boss_papu_papu",
	"boss_komodo_joe",
	"boss_pinstripe",
	"all_trophies",
	"beat_oxide_1",
	"beat_oxide_2",
	"first_ctr_token",
	"all_ctr_tokens",
	"first_purple_token",
	"all_purple_tokens",
	"first_gem",
	"all_gems",
	"first_relic",
	"ten_relics",
	"all_sapphire_relics",
	"first_gold_relic",
	"all_gold_relics",
	"first_platinum_relic",
	"all_platinum_relics",
	"ntropy_first",
	"ntropy_all",
	"oxide_ghost_first",
	"oxide_ghost_all",
	"scrapbook_unlocked",
};

static struct
{
	int initialized;
	int active;
	int testMode;
	int globalBaselined;
	int casualSent;
	NativeRlConn conn;
	char addr[192];
	uint64_t frame;
	uint64_t retryAt;
	uint32_t advSentMask;
	uint32_t globalSentMask;
	char *queue[NATIVE_RL_QUEUE_MAX];
	size_t qhead;
	size_t qcount;
	size_t qoff;
} g_rlAch;

static uint64_t NativeRl_NowMs(void)
{
#ifdef _WIN32
	return (uint64_t)GetTickCount64();
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
#endif
}

static void NativeRl_Close(void)
{
	if (g_rlAch.conn == NATIVE_RL_NO_CONN)
		return;
#ifdef _WIN32
	CloseHandle(g_rlAch.conn);
#else
	close(g_rlAch.conn);
#endif
	g_rlAch.conn = NATIVE_RL_NO_CONN;
	g_rlAch.qoff = 0;
}

static void NativeRl_QueuePush(const char *json, int front)
{
	size_t n;
	char *line;
	if (!json || g_rlAch.qcount >= NATIVE_RL_QUEUE_MAX)
		return;
	n = strlen(json);
	line = (char *)malloc(n + 2);
	if (!line)
		return;
	memcpy(line, json, n);
	line[n] = '\n';
	line[n + 1] = '\0';
	if (front)
	{
		g_rlAch.qhead = (g_rlAch.qhead + NATIVE_RL_QUEUE_MAX - 1) % NATIVE_RL_QUEUE_MAX;
		g_rlAch.queue[g_rlAch.qhead] = line;
	}
	else
	{
		g_rlAch.queue[(g_rlAch.qhead + g_rlAch.qcount) % NATIVE_RL_QUEUE_MAX] = line;
	}
	g_rlAch.qcount++;
}

static void NativeRl_QueuePop(void)
{
	if (g_rlAch.qcount == 0)
		return;
	free(g_rlAch.queue[g_rlAch.qhead]);
	g_rlAch.queue[g_rlAch.qhead] = NULL;
	g_rlAch.qhead = (g_rlAch.qhead + 1) % NATIVE_RL_QUEUE_MAX;
	g_rlAch.qcount--;
	g_rlAch.qoff = 0;
}

static long NativeRl_WriteSome(const char *p, size_t n)
{
#ifdef _WIN32
	DWORD w = 0;
	if (!WriteFile(g_rlAch.conn, p, (DWORD)n, &w, NULL))
		return -1;
	return (long)w;
#else
	ssize_t w = send(g_rlAch.conn, p, n,
#ifdef MSG_NOSIGNAL
	                 MSG_NOSIGNAL
#else
	                 0
#endif
	);
	if (w >= 0)
		return (long)w;
	return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
#endif
}

static void NativeRl_DrainInput(void)
{
	char buf[256];
	if (g_rlAch.conn == NATIVE_RL_NO_CONN)
		return;
#ifdef _WIN32
	DWORD avail = 0;
	if (PeekNamedPipe(g_rlAch.conn, NULL, 0, NULL, &avail, NULL) && avail > 0)
	{
		DWORD got = 0;
		ReadFile(g_rlAch.conn, buf, (DWORD)(avail < sizeof(buf) ? avail : sizeof(buf)), &got, NULL);
	}
#else
	for (;;)
	{
		ssize_t r = recv(g_rlAch.conn, buf, sizeof(buf), 0);
		if (r > 0)
			continue;
		if (r == 0)
			NativeRl_Close();
		break;
	}
#endif
}

static void NativeRl_Flush(void)
{
	while (g_rlAch.conn != NATIVE_RL_NO_CONN && g_rlAch.qcount > 0)
	{
		const char *line = g_rlAch.queue[g_rlAch.qhead];
		size_t len = strlen(line);
		long w = NativeRl_WriteSome(line + g_rlAch.qoff, len - g_rlAch.qoff);
		if (w < 0)
		{
			NativeRl_Close();
			break;
		}
		if (w == 0)
			break;
		g_rlAch.qoff += (size_t)w;
		if (g_rlAch.qoff >= len)
			NativeRl_QueuePop();
	}
}

static void NativeRl_SendHello(void)
{
	char buf[256];
#ifdef CTR_AP
	const char *ver = CTR_AP_VERSION;
#else
	const char *ver = CTR_NATIVE_VERSION;
#endif
	snprintf(buf, sizeof(buf),
	         "{\"t\":\"hello\",\"sdk\":%d,\"console\":\"\",\"memory\":false,\"game\":\"ctr-decrypted\",\"version\":\"%s\"}",
	         NATIVE_RL_SDK_VERSION, ver);
	NativeRl_QueuePush(buf, 1);
}

static void NativeRl_Connect(int wait)
{
	NativeRl_Close();
	g_rlAch.retryAt = NativeRl_NowMs() + NATIVE_RL_RETRY_MS;
	if (g_rlAch.addr[0] == '\0')
		return;
#ifdef _WIN32
	char path[256];
	HANDLE h = INVALID_HANDLE_VALUE;
	int tries;
	if (strncmp(g_rlAch.addr, "\\\\.\\pipe\\", 9) == 0)
		snprintf(path, sizeof(path), "%s", g_rlAch.addr);
	else
		snprintf(path, sizeof(path), "\\\\.\\pipe\\%s", g_rlAch.addr);
	for (tries = 0; tries < (wait ? 4 : 1); tries++)
	{
		h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY || !wait)
			break;
		if (!WaitNamedPipeA(path, 1000))
			break;
	}
	if (h != INVALID_HANDLE_VALUE)
	{
		DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
		SetNamedPipeHandleState(h, &mode, NULL, NULL);
		g_rlAch.conn = h;
		NativeRl_SendHello();
		NativeRl_Flush();
	}
#else
	struct sockaddr_un sa;
	int fd;
	(void)wait;
	if (strlen(g_rlAch.addr) >= sizeof(sa.sun_path))
		return;
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return;
	memset(&sa, 0, sizeof(sa));
	sa.sun_family = AF_UNIX;
	strcpy(sa.sun_path, g_rlAch.addr);
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0)
	{
		close(fd);
		return;
	}
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	g_rlAch.conn = fd;
	NativeRl_SendHello();
	NativeRl_Flush();
#endif
}

static void NativeRl_SendJson(const char *json)
{
	if (!g_rlAch.active)
		return;
	if (g_rlAch.testMode)
	{
		printf("[RL_ACH] %s\n", json);
		return;
	}
	NativeRl_QueuePush(json, 0);
	NativeRl_Flush();
}

static void NativeRl_EmitEvent(int achIndex, int earlier)
{
	char buf[192];
	if (achIndex < 0 || achIndex >= CTR_ACH_COUNT)
		return;
	if (earlier)
	{
		snprintf(buf, sizeof(buf), "{\"t\":\"event\",\"name\":\"%s\",\"frame\":%llu,\"earlier\":true}",
		         kCtrAchEvents[achIndex], (unsigned long long)g_rlAch.frame);
	}
	else
	{
		snprintf(buf, sizeof(buf), "{\"t\":\"event\",\"name\":\"%s\",\"frame\":%llu}",
		         kCtrAchEvents[achIndex], (unsigned long long)g_rlAch.frame);
	}
	NativeRl_SendJson(buf);
}

static uint32_t NativeRl_EvaluateAdvMask(const struct AdvProgress *adv)
{
	uint32_t mask = 0;
	int trophies = 0, ctrTokens = 0, purpleTokens = 0, gems = 0;
	int sapphire = 0, gold = 0, platinum = 0;
	int i;

	if (!adv)
		return 0;

	for (i = 0; i < ADV_REWARD_TROPHY_TRACK_COUNT; i++)
	{
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_TROPHY + i))
			trophies++;
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_CTR_TOKEN + i))
			ctrTokens++;
	}
	for (i = 0; i < ADV_REWARD_PURPLE_TOKEN_COUNT; i++)
	{
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_PURPLE_TOKEN + i))
			purpleTokens++;
	}
	for (i = 0; i < ADV_REWARD_GEM_COUNT; i++)
	{
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_GEM + i))
			gems++;
	}
	for (i = 0; i < ADV_REWARD_RELIC_TRACK_COUNT; i++)
	{
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_SAPPHIRE_RELIC + i))
			sapphire++;
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_GOLD_RELIC + i))
			gold++;
		if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_PLATINUM_RELIC + i))
			platinum++;
	}

	if (trophies >= 1)
		mask |= (1u << CTR_ACH_FIRST_TROPHY);
	if (trophies >= ADV_REWARD_TROPHY_TRACK_COUNT)
		mask |= (1u << CTR_ACH_ALL_TROPHIES);
	if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_BOSS_KEY + 0))
		mask |= (1u << CTR_ACH_BOSS_RIPPER_ROO);
	if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_BOSS_KEY + 1))
		mask |= (1u << CTR_ACH_BOSS_PAPU_PAPU);
	if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_BOSS_KEY + 2))
		mask |= (1u << CTR_ACH_BOSS_KOMODO_JOE);
	if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_FIRST_BOSS_KEY + 3))
		mask |= (1u << CTR_ACH_BOSS_PINSTRIPE);
	if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_BEAT_OXIDE_FIRST))
		mask |= (1u << CTR_ACH_BEAT_OXIDE_1);
	if (CHECK_ADV_BIT(adv->rewards, ADV_REWARD_BEAT_OXIDE_SECOND))
		mask |= (1u << CTR_ACH_BEAT_OXIDE_2);
	if (ctrTokens >= 1)
		mask |= (1u << CTR_ACH_FIRST_CTR_TOKEN);
	if (ctrTokens >= ADV_REWARD_CTR_TOKEN_TRACK_COUNT)
		mask |= (1u << CTR_ACH_ALL_CTR_TOKENS);
	if (purpleTokens >= 1)
		mask |= (1u << CTR_ACH_FIRST_PURPLE_TOKEN);
	if (purpleTokens >= ADV_REWARD_PURPLE_TOKEN_COUNT)
		mask |= (1u << CTR_ACH_ALL_PURPLE_TOKENS);
	if (gems >= 1)
		mask |= (1u << CTR_ACH_FIRST_GEM);
	if (gems >= ADV_REWARD_GEM_COUNT)
		mask |= (1u << CTR_ACH_ALL_GEMS);
	if (sapphire >= 1)
		mask |= (1u << CTR_ACH_FIRST_RELIC);
	if (sapphire >= 10)
		mask |= (1u << CTR_ACH_TEN_RELICS);
	if (sapphire >= ADV_REWARD_RELIC_TRACK_COUNT)
		mask |= (1u << CTR_ACH_ALL_SAPPHIRE_RELICS);
	if (gold >= 1)
		mask |= (1u << CTR_ACH_FIRST_GOLD_RELIC);
	if (gold >= ADV_REWARD_RELIC_TRACK_COUNT)
		mask |= (1u << CTR_ACH_ALL_GOLD_RELICS);
	if (platinum >= 1)
		mask |= (1u << CTR_ACH_FIRST_PLATINUM_RELIC);
	if (platinum >= ADV_REWARD_RELIC_TRACK_COUNT)
		mask |= (1u << CTR_ACH_ALL_PLATINUM_RELICS);
	return mask;
}

static uint32_t NativeRl_EvaluateGlobalMask(const struct GameProgress *prog)
{
	uint32_t mask = 0;
	int tropy = 0, oxide = 0;
	int i;

	if (!prog)
		return 0;

	for (i = 0; i < MEMCARD_HIGH_SCORE_TRACK_COUNT; i++)
	{
		if (prog->highScoreTracks[i].timeTrialFlags & TT_NTROPY_BEATEN)
			tropy++;
		if (prog->highScoreTracks[i].timeTrialFlags & TT_NOXIDE_BEATEN)
			oxide++;
	}
	if (tropy >= 1)
		mask |= (1u << CTR_ACH_NTROPY_FIRST);
	if (tropy >= MEMCARD_HIGH_SCORE_TRACK_COUNT)
		mask |= (1u << CTR_ACH_NTROPY_ALL);
	if (oxide >= 1)
		mask |= (1u << CTR_ACH_OXIDE_GHOST_FIRST);
	if (oxide >= MEMCARD_HIGH_SCORE_TRACK_COUNT)
		mask |= (1u << CTR_ACH_OXIDE_GHOST_ALL);
	if (CHECK_MEMCARD_BIT(prog->unlocks, GAME_UNLOCK_BIT_SCRAPBOOK))
		mask |= (1u << CTR_ACH_SCRAPBOOK_UNLOCKED);
	return mask;
}

void NativeRecompAch_Init(void)
{
	const char *session;
	const char *testEnv;
	if (g_rlAch.initialized)
		return;
	memset(&g_rlAch, 0, sizeof(g_rlAch));
	g_rlAch.initialized = 1;
	g_rlAch.conn = NATIVE_RL_NO_CONN;
	session = getenv("RL_SESSION");
	testEnv = getenv("RL_ACH_TEST");
	if (session && session[0] != '\0')
	{
		snprintf(g_rlAch.addr, sizeof(g_rlAch.addr), "%s", session);
		g_rlAch.active = 1;
		NativeRl_Connect(1);
	}
	else if (testEnv && testEnv[0] != '\0')
	{
		g_rlAch.testMode = 1;
		g_rlAch.active = 1;
	}
}

void NativeRecompAch_Shutdown(void)
{
	if (!g_rlAch.initialized)
		return;
	NativeRl_Flush();
	NativeRl_Close();
	while (g_rlAch.qcount > 0)
		NativeRl_QueuePop();
	g_rlAch.initialized = 0;
	g_rlAch.active = 0;
}

void NativeRecompAch_Casual(const char *reason)
{
	char buf[128];
	if (!g_rlAch.active || !reason || reason[0] == '\0')
		return;
	snprintf(buf, sizeof(buf), "{\"t\":\"casual\",\"reason\":\"%s\"}", reason);
	NativeRl_SendJson(buf);
}

void NativeRecompAch_OnSaveLoaded(void)
{
	char buf[96];
	uint32_t advMask;
	int i;
	if (!g_rlAch.active)
		return;
	snprintf(buf, sizeof(buf), "{\"t\":\"save_loaded\",\"frame\":%llu}", (unsigned long long)g_rlAch.frame);
	NativeRl_SendJson(buf);
	advMask = NativeRl_EvaluateAdvMask(&sdata->advProgress);
	g_rlAch.advSentMask = advMask;
	for (i = 0; i < CTR_ACH_COUNT; i++)
	{
		if (advMask & (1u << i))
			NativeRl_EmitEvent(i, 1);
	}
}

void NativeRecompAch_Frame(struct GameTracker *gGT)
{
	uint32_t advMask;
	uint32_t globalMask;
	uint32_t diff;
	int i;

	if (!g_rlAch.active)
		return;

	g_rlAch.frame++;
	if (!g_rlAch.testMode)
	{
		if (g_rlAch.conn == NATIVE_RL_NO_CONN && NativeRl_NowMs() >= g_rlAch.retryAt)
			NativeRl_Connect(0);
		NativeRl_DrainInput();
		NativeRl_Flush();
	}

	if (gGT != NULL && !g_rlAch.casualSent)
	{
		const u32 cheatMask = CHEAT_WUMPA | CHEAT_MASK | CHEAT_TURBO | CHEAT_BOMBS |
		                      CHEAT_INVISIBLE | CHEAT_ENGINE | CHEAT_ICY | CHEAT_TURBOPAD;
		if ((gGT->gameMode2 & cheatMask) != 0)
		{
			g_rlAch.casualSent = 1;
			NativeRecompAch_Casual("cheats");
		}
	}

	if ((g_rlAch.frame & 0x0Fu) != 0)
		return;

	globalMask = NativeRl_EvaluateGlobalMask(&GAME_SAVE.progress);
	if (!g_rlAch.globalBaselined)
	{
		g_rlAch.globalBaselined = 1;
		g_rlAch.globalSentMask = globalMask;
		for (i = 0; i < CTR_ACH_COUNT; i++)
		{
			if (globalMask & (1u << i))
				NativeRl_EmitEvent(i, 1);
		}
	}
	else
	{
		diff = globalMask & ~g_rlAch.globalSentMask;
		if (diff != 0)
		{
			g_rlAch.globalSentMask |= diff;
			for (i = 0; i < CTR_ACH_COUNT; i++)
			{
				if (diff & (1u << i))
					NativeRl_EmitEvent(i, 0);
			}
		}
	}

	if (gGT != NULL && (gGT->gameMode1 & ADVENTURE_MODE) != 0)
	{
		advMask = NativeRl_EvaluateAdvMask(&sdata->advProgress);
		diff = advMask & ~g_rlAch.advSentMask;
		if (diff != 0)
		{
			g_rlAch.advSentMask |= diff;
			for (i = 0; i < CTR_ACH_COUNT; i++)
			{
				if (diff & (1u << i))
					NativeRl_EmitEvent(i, 0);
			}
		}
	}
}
