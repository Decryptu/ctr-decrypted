#include <platform/native_memcard.h>

#include <macros.h>

#include "platform/native_backup.h"
#include "platform/native_fs_utf8.h"
#include "platform/native_path.h"

#include <errno.h>
#if defined(_WIN32)
#include "platform/native_win32.h"
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <string.h>
#include <time.h>

#define NATIVE_MEMCARD_MAX_FOUND_FILES 256
#define NATIVE_MEMCARD_MAX_NAME        64
#define NATIVE_MEMCARD_MAX_PATH        512
#define NATIVE_MEMCARD_COPY_BUFFER     8192
#define NATIVE_MEMCARD_DEFAULT_ROOT    "memcards"
#define NATIVE_MEMCARD_REPLAY_ROOT     "replays"
#define NATIVE_MEMCARD_CUSTOM_RECORDS  "custom-records"
#define NATIVE_MEMCARD_RETAIL_RECORDS  "records"
#define NATIVE_MEMCARD_SLOT_COUNT      2

struct NativeMemcardFindState
{
	char names[NATIVE_MEMCARD_MAX_FOUND_FILES][NATIVE_MEMCARD_MAX_NAME];
	int count;
	int index;
};

struct NativeMemcardDeviceName
{
	const char *name;
	int slot;
};

global_variable struct NativeMemcardFindState s_memcardFind;
global_variable char s_memcardRoot[NATIVE_MEMCARD_MAX_PATH];
global_variable char s_memcardResolvedPath[NATIVE_MEMCARD_MAX_PATH];

internal struct NativeMemcardDeviceName NativeMemcard_ParseDeviceName(const char *save_name)
{
	struct NativeMemcardDeviceName result = {save_name, 0};

	if (save_name == NULL)
	{
		result.name = "";
		return result;
	}

	if ((save_name[0] == 'b') && (save_name[1] == 'u') && (save_name[2] >= '0') && (save_name[2] <= '9') && (save_name[3] >= '0') && (save_name[3] <= '9') &&
	    (save_name[4] == ':'))
	{
		result.name = save_name + 5;
		result.slot = (save_name[2] == '0') ? save_name[3] - '0' : save_name[2] - '0';
		result.slot %= NATIVE_MEMCARD_SLOT_COUNT;
	}

	return result;
}

internal const char *NativeMemcard_ActiveRoot(void)
{
	if (s_memcardRoot[0] == '\0')
	{
		return NATIVE_MEMCARD_DEFAULT_ROOT;
	}

	return s_memcardRoot;
}

internal int NativeMemcard_CopyString(char *dst, int dst_size, const char *src)
{
	int i;

	if (dst_size <= 0)
	{
		return 0;
	}

	for (i = 0; (i < dst_size - 1) && (src[i] != '\0'); i++)
	{
		dst[i] = src[i];
	}

	dst[i] = '\0';
	return src[i] == '\0';
}

internal int NativeMemcard_IsCtrSaveName(const char *name)
{
	return (strcmp(name, "BASCUS-94426-SLOTS") == 0) || (strncmp(name, "BASCUS-94426G", 13) == 0);
}

internal int NativeMemcard_JoinPath(char *dst, int dst_size, const char *left, const char *right)
{
	return NativePath_Join(dst, (size_t)dst_size, NativeStr8_FromCString(left), NativeStr8_FromCString(right));
}

internal int NativeMemcard_SlotDir(char *dst, int dst_size, int slot)
{
	if (slot < 0)
	{
		slot = 0;
	}

	int written = snprintf(dst, (size_t)dst_size, "slot%d", slot);
	return (written >= 0) && (written < dst_size);
}

internal int NativeMemcard_BuildSlotRoot(char *dst, int dst_size, const char *root, int slot)
{
	char slotDir[16];

	if (!NativeMemcard_SlotDir(slotDir, sizeof(slotDir), slot))
	{
		return 0;
	}

	return NativeMemcard_JoinPath(dst, dst_size, root, slotDir);
}

internal int NativeMemcard_PathExists(const char *path)
{
#if defined(_WIN32)
	DWORD attributes;

	if ((path == NULL) || (path[0] == '\0'))
		return 0;

	attributes = GetFileAttributesA(path);
	return attributes != INVALID_FILE_ATTRIBUTES;
#else
	struct stat st;

	if ((path == NULL) || (path[0] == '\0'))
	{
		return 0;
	}

	return stat(path, &st) == 0;
#endif
}

int NativeMemcard_FirstCardDirectory(char *out, int capacity)
{
	return NativeMemcard_BuildSlotRoot(out, capacity, NativeMemcard_ActiveRoot(), 0);
}

int NativeMemcard_ResolveRecordsDir(const char *default_dir, char *out, int capacity)
{
	if ((default_dir == NULL) || (default_dir[0] == '\0') || (out == NULL) || (capacity <= 0))
	{
		return 0;
	}
	if (s_memcardRoot[0] == '\0')
	{
		return NativeMemcard_CopyString(out, capacity, default_dir);
	}
	return NativeMemcard_JoinPath(out, capacity, s_memcardRoot, default_dir);
}

internal int NativeMemcard_ResolveReplayRoot(const char *memcard_root, char *out, int capacity)
{
	if ((memcard_root == NULL) || (memcard_root[0] == '\0') || (strcmp(memcard_root, NATIVE_MEMCARD_DEFAULT_ROOT) == 0))
	{
		return NativeMemcard_CopyString(out, capacity, NATIVE_MEMCARD_REPLAY_ROOT);
	}
	return NativeMemcard_JoinPath(out, capacity, memcard_root, NATIVE_MEMCARD_REPLAY_ROOT);
}

internal int NativeMemcard_ResolveCompanionDir(const char *memcard_root, const char *name, char *out, int capacity)
{
	if ((memcard_root == NULL) || (memcard_root[0] == '\0') || (strcmp(memcard_root, NATIVE_MEMCARD_DEFAULT_ROOT) == 0))
	{
		return NativeMemcard_CopyString(out, capacity, name);
	}
	return NativeMemcard_JoinPath(out, capacity, memcard_root, name);
}

internal int NativeMemcard_PathIsDirectory(const char *path)
{
#if defined(_WIN32)
	DWORD attributes;

	if ((path == NULL) || (path[0] == '\0'))
		return 0;

	attributes = GetFileAttributesA(path);
	return (attributes != INVALID_FILE_ATTRIBUTES) && ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
#else
	struct stat st;

	if ((path == NULL) || (path[0] == '\0'))
	{
		return 0;
	}
	if (stat(path, &st) != 0)
	{
		return 0;
	}

	return S_ISDIR(st.st_mode);
#endif
}

internal int NativeMemcard_MakeDir(const char *path)
{
	if ((path == NULL) || (path[0] == '\0'))
	{
		return 0;
	}

#if defined(_WIN32)
	if (CreateDirectoryA(path, NULL) != 0)
		return 1;

	return GetLastError() == ERROR_ALREADY_EXISTS;
#else
	if (mkdir(path, 0777) == 0)
	{
		return 1;
	}

	return errno == EEXIST;
#endif
}

internal int NativeMemcard_EnsureSlotRoot(const char *root, int slot)
{
	char slotRoot[NATIVE_MEMCARD_MAX_PATH];

	if (!NativeMemcard_MakeDir(root))
	{
		return 0;
	}
	if (!NativeMemcard_BuildSlotRoot(slotRoot, sizeof(slotRoot), root, slot))
	{
		return 0;
	}

	return NativeMemcard_MakeDir(slotRoot);
}

internal int NativeMemcard_BuildPathFromDeviceName(char *dst, int dst_size, const char *save_name, int ensureSlotRoot)
{
	struct NativeMemcardDeviceName device = NativeMemcard_ParseDeviceName(save_name);
	const char *root = NativeMemcard_ActiveRoot();
	char slotRoot[NATIVE_MEMCARD_MAX_PATH];

	if (ensureSlotRoot != 0)
	{
		if (!NativeMemcard_EnsureSlotRoot(root, device.slot))
		{
			return 0;
		}
	}
	if (!NativeMemcard_BuildSlotRoot(slotRoot, sizeof(slotRoot), root, device.slot))
	{
		return 0;
	}

	return NativeMemcard_JoinPath(dst, dst_size, slotRoot, device.name);
}

internal const char *NativeMemcard_PathFromDeviceName(const char *save_name, int ensureSlotRoot)
{
	if (!NativeMemcard_BuildPathFromDeviceName(s_memcardResolvedPath, sizeof(s_memcardResolvedPath), save_name, ensureSlotRoot))
	{
		s_memcardResolvedPath[0] = '\0';
	}
	return s_memcardResolvedPath;
}

internal enum NativeMemcardResult NativeMemcard_CopyFile(const char *src_path, const char *dst_path)
{
	unsigned char buffer[NATIVE_MEMCARD_COPY_BUFFER];
	size_t read_bytes;
	enum NativeMemcardResult result = NATIVE_MEMCARD_OK;

	FILE *src = fopen(src_path, "rb");
	if (src == NULL)
	{
		return NATIVE_MEMCARD_NOT_FOUND;
	}

	FILE *dst = fopen(dst_path, "wb");
	if (dst == NULL)
	{
		fclose(src);
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

	while ((read_bytes = fread(buffer, 1, sizeof(buffer), src)) != 0)
	{
		if (fwrite(buffer, 1, read_bytes, dst) != read_bytes)
		{
			result = NATIVE_MEMCARD_IO_ERROR;
			break;
		}
	}

	if (ferror(src) != 0)
	{
		result = NATIVE_MEMCARD_IO_ERROR;
	}

	if (fclose(dst) != 0)
	{
		result = NATIVE_MEMCARD_IO_ERROR;
	}
	fclose(src);
	if (result != NATIVE_MEMCARD_OK)
	{
		// A cut-off copy would be taken for the save, and never copied again.
		remove(dst_path);
	}
	return result;
}

internal enum NativeMemcardResult NativeMemcard_CopyOneSave(const char *src_root, const char *dst_root, const char *name, int overwrite)
{
	char src_path[NATIVE_MEMCARD_MAX_PATH];
	char dst_path[NATIVE_MEMCARD_MAX_PATH];

	if (!NativeMemcard_JoinPath(src_path, sizeof(src_path), src_root, name))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}
	if (!NativeMemcard_JoinPath(dst_path, sizeof(dst_path), dst_root, name))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}
	if (NativeMemcard_PathIsDirectory(src_path))
	{
		return NATIVE_MEMCARD_OK;
	}
	if ((overwrite == 0) && NativeMemcard_PathExists(dst_path))
	{
		return NATIVE_MEMCARD_OK;
	}

	return NativeMemcard_CopyFile(src_path, dst_path);
}

internal enum NativeMemcardResult NativeMemcard_CopyAllFilesFromDir(const char *src_root, const char *dst_root, int overwrite)
{
	enum NativeMemcardResult result;

	if (!NativeMemcard_PathExists(src_root))
	{
		return NATIVE_MEMCARD_OK;
	}
	if (!NativeMemcard_MakeDir(dst_root))
	{
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

#if defined(_WIN32)
	{
		char search_path[NATIVE_MEMCARD_MAX_PATH];
		WIN32_FIND_DATAA find_data;
		HANDLE find_handle;

		if (!NativeMemcard_JoinPath(search_path, sizeof(search_path), src_root, "*"))
			return NATIVE_MEMCARD_IO_ERROR;

		find_handle = FindFirstFileA(search_path, &find_data);
		if (find_handle == INVALID_HANDLE_VALUE)
			return NATIVE_MEMCARD_OK;

		do
		{
			if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
				continue;

			result = NativeMemcard_CopyOneSave(src_root, dst_root, find_data.cFileName, overwrite);
			if (result != NATIVE_MEMCARD_OK)
			{
				FindClose(find_handle);
				return result;
			}
		} while (FindNextFileA(find_handle, &find_data) != 0);

		FindClose(find_handle);
	}
#else
	{
		DIR *dir_handle = opendir(src_root);
		struct dirent *entry;

		if (dir_handle == NULL)
		{
			return NATIVE_MEMCARD_OK;
		}

		while ((entry = readdir(dir_handle)) != NULL)
		{
			char src_path[NATIVE_MEMCARD_MAX_PATH];
			if ((strcmp(entry->d_name, ".") == 0) || (strcmp(entry->d_name, "..") == 0))
			{
				continue;
			}
			if (!NativeMemcard_JoinPath(src_path, sizeof(src_path), src_root, entry->d_name) ||
			    NativeMemcard_PathIsDirectory(src_path))
			{
				continue;
			}

			result = NativeMemcard_CopyOneSave(src_root, dst_root, entry->d_name, overwrite);
			if (result != NATIVE_MEMCARD_OK)
			{
				closedir(dir_handle);
				return result;
			}
		}

		closedir(dir_handle);
	}
#endif

	return NATIVE_MEMCARD_OK;
}

internal enum NativeMemcardResult NativeMemcard_CopyCtrSavesFromDir(const char *src_root, const char *dst_root, int overwrite)
{
	enum NativeMemcardResult result;

	if (!NativeMemcard_PathExists(src_root))
	{
		return NATIVE_MEMCARD_OK;
	}
	if (!NativeMemcard_MakeDir(dst_root))
	{
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

#if defined(_WIN32)
	{
		char search_path[NATIVE_MEMCARD_MAX_PATH];
		WIN32_FIND_DATAA find_data;
		HANDLE find_handle;

		if (!NativeMemcard_JoinPath(search_path, sizeof(search_path), src_root, "BASCUS-94426*"))
			return NATIVE_MEMCARD_IO_ERROR;

		find_handle = FindFirstFileA(search_path, &find_data);
		if (find_handle == INVALID_HANDLE_VALUE)
			return NATIVE_MEMCARD_OK;

		do
		{
			if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
				continue;
			if (!NativeMemcard_IsCtrSaveName(find_data.cFileName))
				continue;

			result = NativeMemcard_CopyOneSave(src_root, dst_root, find_data.cFileName, overwrite);
			if (result != NATIVE_MEMCARD_OK)
			{
				FindClose(find_handle);
				return result;
			}
		} while (FindNextFileA(find_handle, &find_data) != 0);

		FindClose(find_handle);
	}
#else
	{
		DIR *dir_handle = opendir(src_root);
		struct dirent *entry;

		if (dir_handle == NULL)
		{
			return NATIVE_MEMCARD_OK;
		}

		while ((entry = readdir(dir_handle)) != NULL)
		{
			if (!NativeMemcard_IsCtrSaveName(entry->d_name))
			{
				continue;
			}

			result = NativeMemcard_CopyOneSave(src_root, dst_root, entry->d_name, overwrite);
			if (result != NATIVE_MEMCARD_OK)
			{
				closedir(dir_handle);
				return result;
			}
		}

		closedir(dir_handle);
	}
#endif

	return NATIVE_MEMCARD_OK;
}

#if !defined(_WIN32)
internal int NativeMemcard_MatchesPattern(const char *name, const char *pattern)
{
	while (*pattern != '\0')
	{
		if (*pattern == '*')
		{
			pattern++;
			if (*pattern == '\0')
			{
				return 1;
			}

			while (*name != '\0')
			{
				if (NativeMemcard_MatchesPattern(name, pattern) != 0)
				{
					return 1;
				}
				name++;
			}

			return 0;
		}

		if ((*pattern != '?') && (*pattern != *name))
		{
			return 0;
		}

		if (*name == '\0')
		{
			return 0;
		}

		name++;
		pattern++;
	}

	return *name == '\0';
}
#endif

internal void NativeMemcard_SplitPattern(const char *path, char *dir, int dir_size, char *pattern, int pattern_size)
{
	const char *slash = strrchr(path, '/');
#if defined(_WIN32)
	const char *backslash = strrchr(path, '\\');
	if ((slash == NULL) || ((backslash != NULL) && (backslash > slash)))
		slash = backslash;
#endif

	if (slash == NULL)
	{
		NativeMemcard_CopyString(dir, dir_size, ".");
		NativeMemcard_CopyString(pattern, pattern_size, path);
		return;
	}

	{
		int dir_len = (int)(slash - path);

		if (dir_len <= 0)
		{
			NativeMemcard_CopyString(dir, dir_size, ".");
		}
		else
		{
			if (dir_len >= dir_size)
			{
				dir_len = dir_size - 1;
			}

			memcpy(dir, path, dir_len);
			dir[dir_len] = '\0';
		}

		NativeMemcard_CopyString(pattern, pattern_size, slash + 1);
	}
}

internal int NativeMemcard_CompareNames(const char *left, const char *right)
{
	return strcmp(left, right) > 0;
}

internal void NativeMemcard_AddFoundName(const char *name)
{
	int i;

	/* AP room settings and transaction files are not retail card entries. */
	if (strncmp(name, "BASCUS-94426-SLOTS.ap.json", sizeof("BASCUS-94426-SLOTS.ap.json") - 1) == 0 ||
	    s_memcardFind.count >= NATIVE_MEMCARD_MAX_FOUND_FILES)
	{
		return;
	}

	int insert = s_memcardFind.count;
	for (i = 0; i < s_memcardFind.count; i++)
	{
		if (NativeMemcard_CompareNames(s_memcardFind.names[i], name) != 0)
		{
			insert = i;
			break;
		}
	}

	for (i = s_memcardFind.count; i > insert; i--)
	{
		memcpy(s_memcardFind.names[i], s_memcardFind.names[i - 1], sizeof(s_memcardFind.names[i]));
	}

	NativeMemcard_CopyString(s_memcardFind.names[insert], sizeof(s_memcardFind.names[insert]), name);
	s_memcardFind.count++;
}

internal void NativeMemcard_BuildFindList(const char *pattern)
{
	const char *path = NativeMemcard_PathFromDeviceName(pattern, 0);
	char dir[NATIVE_MEMCARD_MAX_PATH];
	char file_pattern[NATIVE_MEMCARD_MAX_NAME];

	memset(&s_memcardFind, 0, sizeof(s_memcardFind));
	NativeMemcard_SplitPattern(path, dir, sizeof(dir), file_pattern, sizeof(file_pattern));

#if defined(_WIN32)
	{
		char search_path[NATIVE_MEMCARD_MAX_PATH];
		WIN32_FIND_DATAA find_data;
		HANDLE find_handle;

		if (strcmp(dir, ".") == 0)
			NativeMemcard_CopyString(search_path, sizeof(search_path), file_pattern);
		else if (!NativeMemcard_JoinPath(search_path, sizeof(search_path), dir, file_pattern))
			return;

		find_handle = FindFirstFileA(search_path, &find_data);
		if (find_handle == INVALID_HANDLE_VALUE)
			return;

		do
		{
			if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
				NativeMemcard_AddFoundName(find_data.cFileName);
		} while (FindNextFileA(find_handle, &find_data) != 0);

		FindClose(find_handle);
	}
#else
	{
		DIR *dir_handle = opendir(dir);
		struct dirent *entry;

		if (dir_handle == NULL)
		{
			return;
		}

		while ((entry = readdir(dir_handle)) != NULL)
		{
			if (NativeMemcard_MatchesPattern(entry->d_name, file_pattern) != 0)
			{
				NativeMemcard_AddFoundName(entry->d_name);
			}
		}

		closedir(dir_handle);
	}
#endif
}

enum NativeMemcardResult NativeMemcard_SetRoot(const char *root_path)
{
	if ((root_path == NULL) || (root_path[0] == '\0') || (strcmp(root_path, ".") == 0))
	{
		NativeMemcard_ClearRoot();
		return NATIVE_MEMCARD_OK;
	}

	if (!NativePath_NormalizeSlashes(s_memcardRoot, sizeof(s_memcardRoot), NativeStr8_FromCString(root_path)))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	memset(&s_memcardFind, 0, sizeof(s_memcardFind));
	return NATIVE_MEMCARD_OK;
}

void NativeMemcard_ClearRoot(void)
{
	s_memcardRoot[0] = '\0';
	s_memcardResolvedPath[0] = '\0';
	memset(&s_memcardFind, 0, sizeof(s_memcardFind));
}

enum NativeMemcardResult NativeMemcard_RemoveRoot(const char *root_path)
{
	if ((root_path == NULL) || (root_path[0] == '\0') || (strcmp(root_path, ".") == 0))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}
	if (strcmp(root_path, NATIVE_MEMCARD_DEFAULT_ROOT) == 0)
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	if (!NativeMemcard_PathExists(root_path))
	{
		return NATIVE_MEMCARD_OK;
	}

#if defined(_WIN32)
	{
		char search_path[NATIVE_MEMCARD_MAX_PATH];
		WIN32_FIND_DATAA find_data;
		HANDLE find_handle;

		if (!NativeMemcard_JoinPath(search_path, sizeof(search_path), root_path, "*"))
			return NATIVE_MEMCARD_IO_ERROR;

		find_handle = FindFirstFileA(search_path, &find_data);
		if (find_handle != INVALID_HANDLE_VALUE)
		{
			do
			{
				char file_path[NATIVE_MEMCARD_MAX_PATH];

				if ((strcmp(find_data.cFileName, ".") == 0) || (strcmp(find_data.cFileName, "..") == 0))
					continue;
				if (!NativeMemcard_JoinPath(file_path, sizeof(file_path), root_path, find_data.cFileName))
				{
					FindClose(find_handle);
					return NATIVE_MEMCARD_IO_ERROR;
				}
				if ((find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
				{
					if (NativeMemcard_RemoveRoot(file_path) != NATIVE_MEMCARD_OK)
					{
						FindClose(find_handle);
						return NATIVE_MEMCARD_IO_ERROR;
					}
				}
				else if (DeleteFileA(file_path) == 0)
				{
					FindClose(find_handle);
					return NATIVE_MEMCARD_IO_ERROR;
				}
			} while (FindNextFileA(find_handle, &find_data) != 0);

			FindClose(find_handle);
		}

		if (RemoveDirectoryA(root_path) == 0)
			return NATIVE_MEMCARD_IO_ERROR;
	}
#else
	{
		DIR *dir_handle = opendir(root_path);
		struct dirent *entry;

		if (dir_handle != NULL)
		{
			while ((entry = readdir(dir_handle)) != NULL)
			{
				char file_path[NATIVE_MEMCARD_MAX_PATH];

				if ((strcmp(entry->d_name, ".") == 0) || (strcmp(entry->d_name, "..") == 0))
				{
					continue;
				}
				if (!NativeMemcard_JoinPath(file_path, sizeof(file_path), root_path, entry->d_name))
				{
					closedir(dir_handle);
					return NATIVE_MEMCARD_IO_ERROR;
				}
				if (NativeMemcard_PathIsDirectory(file_path))
				{
					if (NativeMemcard_RemoveRoot(file_path) != NATIVE_MEMCARD_OK)
					{
						closedir(dir_handle);
						return NATIVE_MEMCARD_IO_ERROR;
					}
				}
				else if (unlink(file_path) != 0)
				{
					closedir(dir_handle);
					return NATIVE_MEMCARD_IO_ERROR;
				}
			}

			closedir(dir_handle);
		}

		if (rmdir(root_path) != 0)
		{
			return NATIVE_MEMCARD_IO_ERROR;
		}
	}
#endif

	return NATIVE_MEMCARD_OK;
}

enum NativeMemcardResult NativeMemcard_CloneRoot(const char *src_root, const char *dst_root)
{
	if ((dst_root == NULL) || (dst_root[0] == '\0') || (strcmp(dst_root, ".") == 0))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	if ((src_root == NULL) || (src_root[0] == '\0'))
	{
		src_root = NATIVE_MEMCARD_DEFAULT_ROOT;
	}
	if (strcmp(src_root, dst_root) == 0)
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	enum NativeMemcardResult result = NativeMemcard_RemoveRoot(dst_root);
	if (result != NATIVE_MEMCARD_OK)
	{
		return result;
	}

	if (!NativeMemcard_MakeDir(dst_root))
	{
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

	if (NativeMemcard_PathExists(src_root))
	{
		for (int slot = 0; slot < NATIVE_MEMCARD_SLOT_COUNT; slot++)
		{
			char srcSlotRoot[NATIVE_MEMCARD_MAX_PATH];
			char dstSlotRoot[NATIVE_MEMCARD_MAX_PATH];

			if (!NativeMemcard_BuildSlotRoot(srcSlotRoot, sizeof(srcSlotRoot), src_root, slot))
			{
				return NATIVE_MEMCARD_IO_ERROR;
			}
			if (!NativeMemcard_BuildSlotRoot(dstSlotRoot, sizeof(dstSlotRoot), dst_root, slot))
			{
				return NATIVE_MEMCARD_IO_ERROR;
			}
			if (!NativeMemcard_PathExists(srcSlotRoot))
			{
				continue;
			}

			result = NativeMemcard_CopyCtrSavesFromDir(srcSlotRoot, dstSlotRoot, 1);
			if (result != NATIVE_MEMCARD_OK)
			{
				return result;
			}
		}
	}

	// Also clone ghost input replays (.rpl) and file-backed Time Trial records
	// so recording/playback sandboxes stay isolated from live files.
	{
		char srcReplayRoot[NATIVE_MEMCARD_MAX_PATH];
		char dstReplayRoot[NATIVE_MEMCARD_MAX_PATH];

		if (!NativeMemcard_ResolveReplayRoot(src_root, srcReplayRoot, sizeof(srcReplayRoot)) ||
		    !NativeMemcard_ResolveReplayRoot(dst_root, dstReplayRoot, sizeof(dstReplayRoot)))
		{
			return NATIVE_MEMCARD_IO_ERROR;
		}
		if (NativeMemcard_PathExists(srcReplayRoot))
		{
			for (int slot = 0; slot < NATIVE_MEMCARD_SLOT_COUNT; slot++)
			{
				char srcSlotRoot[NATIVE_MEMCARD_MAX_PATH];
				char dstSlotRoot[NATIVE_MEMCARD_MAX_PATH];

				if (!NativeMemcard_BuildSlotRoot(srcSlotRoot, sizeof(srcSlotRoot), srcReplayRoot, slot) ||
				    !NativeMemcard_BuildSlotRoot(dstSlotRoot, sizeof(dstSlotRoot), dstReplayRoot, slot))
				{
					return NATIVE_MEMCARD_IO_ERROR;
				}
				if (!NativeMemcard_PathExists(srcSlotRoot))
				{
					continue;
				}
				if (!NativeMemcard_MakeDir(dstReplayRoot))
				{
					return NATIVE_MEMCARD_OPEN_FAILED;
				}
				result = NativeMemcard_CopyAllFilesFromDir(srcSlotRoot, dstSlotRoot, 1);
				if (result != NATIVE_MEMCARD_OK)
				{
					return result;
				}
			}
		}
	}

	{
		const char *companionDirs[2] = {NATIVE_MEMCARD_CUSTOM_RECORDS, NATIVE_MEMCARD_RETAIL_RECORDS};
		for (int i = 0; i < 2; i++)
		{
			char srcDir[NATIVE_MEMCARD_MAX_PATH];
			char dstDir[NATIVE_MEMCARD_MAX_PATH];

			if (!NativeMemcard_ResolveCompanionDir(src_root, companionDirs[i], srcDir, sizeof(srcDir)) ||
			    !NativeMemcard_ResolveCompanionDir(dst_root, companionDirs[i], dstDir, sizeof(dstDir)))
			{
				return NATIVE_MEMCARD_IO_ERROR;
			}
			result = NativeMemcard_CopyAllFilesFromDir(srcDir, dstDir, 1);
			if (result != NATIVE_MEMCARD_OK)
			{
				return result;
			}
		}
	}

	return NATIVE_MEMCARD_OK;
}

enum NativeMemcardResult NativeMemcard_CloneCurrentRoot(const char *dst_root)
{
	return NativeMemcard_CloneRoot(NativeMemcard_ActiveRoot(), dst_root);
}

int NativeMemcard_FindFirstFile(const char *pattern, char *dst_name, int dst_size)
{
	NativeMemcard_BuildFindList(pattern);
	s_memcardFind.index = 0;
	return NativeMemcard_FindNextFile(dst_name, dst_size);
}

int NativeMemcard_FindNextFile(char *dst_name, int dst_size)
{
	if (s_memcardFind.index >= s_memcardFind.count)
	{
		return 0;
	}

	NativeMemcard_CopyString(dst_name, dst_size, s_memcardFind.names[s_memcardFind.index]);
	s_memcardFind.index++;
	return 1;
}

int NativeMemcard_FileExists(const char *save_name)
{
	const char *path = NativeMemcard_PathFromDeviceName(save_name, 0);
	FILE *file = fopen(path, "rb");

	if (file == NULL)
	{
		return 0;
	}

	fclose(file);
	return 1;
}

enum NativeMemcardResult NativeMemcard_RemoveFile(const char *save_name)
{
	const char *path = NativeMemcard_PathFromDeviceName(save_name, 0);

	return remove(path) == 0 ? NATIVE_MEMCARD_OK : NATIVE_MEMCARD_NOT_FOUND;
}

enum NativeMemcardResult NativeMemcard_ReadSaveData(const char *save_name, unsigned char *dst, int byte_count, int data_offset)
{
	const char *path = NativeMemcard_PathFromDeviceName(save_name, 0);

	FILE *file = fopen(path, "rb");
	if (file == NULL)
	{
		return NATIVE_MEMCARD_NOT_FOUND;
	}

	if (fseek(file, data_offset, SEEK_SET) != 0)
	{
		fclose(file);
		return NATIVE_MEMCARD_IO_ERROR;
	}

	size_t read_bytes = fread(dst, 1, byte_count, file);
	fclose(file);

	return read_bytes == (size_t)byte_count ? NATIVE_MEMCARD_OK : NATIVE_MEMCARD_IO_ERROR;
}

enum NativeMemcardResult NativeMemcard_WriteSaveData(const char *save_name, const void *icon, int icon_byte_count, const unsigned char *src, int byte_count)
{
	char path[NATIVE_MEMCARD_MAX_PATH];
	char temp_path[NATIVE_MEMCARD_MAX_PATH + 1];
	const char *slash;

	// The default root is the player's own card; a replay's copied root is not.
	if (s_memcardRoot[0] == '\0')
	{
		NativeBackup_BeforeSave(time(NULL));
	}

	if (!NativeMemcard_CopyString(path, sizeof(path), NativeMemcard_PathFromDeviceName(save_name, 1)))
	{
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

	// Written beside the save as ~name, then moved over it, so a crash or a full
	// disk mid-write leaves the previous save whole. The ~ keeps the temporary
	// file out of the game's BASCUS* save search.
	slash = strrchr(path, '/');
	slash = (slash != NULL) ? slash + 1 : path;
	{
		const size_t dir_length = (size_t)(slash - path);
		const size_t name_length = strlen(slash);
		memcpy(temp_path, path, dir_length);
		temp_path[dir_length] = '~';
		memcpy(temp_path + dir_length + 1, slash, name_length + 1);
	}

	FILE *file = fopen(temp_path, "wb");
	if (file == NULL)
	{
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

	size_t wrote_icon = fwrite(icon, 1, icon_byte_count, file);
	size_t wrote_data = fwrite(src, 1, byte_count, file);
	int flushed = NativeFs_FlushToDisk(file);
	fclose(file);

	if ((wrote_icon != (size_t)icon_byte_count) || (wrote_data != (size_t)byte_count) || !flushed || !NativeFs_Replace(temp_path, path))
	{
		remove(temp_path);
		return NATIVE_MEMCARD_IO_ERROR;
	}

	return NATIVE_MEMCARD_OK;
}

internal int NativeMemcard_BuildReplayPath(char *dst, int dst_size, int slot, const char *ghost_name, int ensure_root)
{
	char replayRoot[NATIVE_MEMCARD_MAX_PATH];
	char slotRoot[NATIVE_MEMCARD_MAX_PATH];
	char replayName[NATIVE_MEMCARD_MAX_NAME];
	int written;

	if ((ghost_name == NULL) || (ghost_name[0] == '\0'))
	{
		return 0;
	}

	if (!NativeMemcard_ResolveReplayRoot(s_memcardRoot, replayRoot, sizeof(replayRoot)))
	{
		return 0;
	}

	if (ensure_root != 0)
	{
		if (!NativeMemcard_EnsureSlotRoot(replayRoot, slot))
		{
			return 0;
		}
	}

	if (!NativeMemcard_BuildSlotRoot(slotRoot, sizeof(slotRoot), replayRoot, slot))
	{
		return 0;
	}

	written = snprintf(replayName, sizeof(replayName), "%s.rpl", ghost_name);
	if ((written < 0) || (written >= (int)sizeof(replayName)))
	{
		return 0;
	}

	return NativeMemcard_JoinPath(dst, dst_size, slotRoot, replayName);
}

int NativeMemcard_ReplaySize(int slot, const char *ghost_name)
{
	char path[NATIVE_MEMCARD_MAX_PATH];
	FILE *file;
	long size;

	if (!NativeMemcard_BuildReplayPath(path, sizeof(path), slot, ghost_name, 0))
	{
		return -1;
	}

	file = fopen(path, "rb");
	if (file == NULL)
	{
		return -1;
	}

	if (fseek(file, 0, SEEK_END) != 0)
	{
		fclose(file);
		return -1;
	}

	size = ftell(file);
	fclose(file);
	return (size < 0) ? -1 : (int)size;
}

enum NativeMemcardResult NativeMemcard_ReadReplayData(int slot, const char *ghost_name, void *dst, int byte_count, int data_offset)
{
	char path[NATIVE_MEMCARD_MAX_PATH];
	FILE *file;
	size_t read_bytes;

	if (!NativeMemcard_BuildReplayPath(path, sizeof(path), slot, ghost_name, 0))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	file = fopen(path, "rb");
	if (file == NULL)
	{
		return NATIVE_MEMCARD_NOT_FOUND;
	}

	if (fseek(file, data_offset, SEEK_SET) != 0)
	{
		fclose(file);
		return NATIVE_MEMCARD_IO_ERROR;
	}

	read_bytes = fread(dst, 1, byte_count, file);
	fclose(file);
	return read_bytes == (size_t)byte_count ? NATIVE_MEMCARD_OK : NATIVE_MEMCARD_IO_ERROR;
}

enum NativeMemcardResult NativeMemcard_WriteReplayData(int slot, const char *ghost_name, const void *header, int header_size, const void *frames, int frames_size)
{
	char path[NATIVE_MEMCARD_MAX_PATH];
	char temp_path[NATIVE_MEMCARD_MAX_PATH + 1];
	const char *slash;
	FILE *file;
	size_t wrote_header;
	size_t wrote_frames;
	int flushed;

	if (!NativeMemcard_BuildReplayPath(path, sizeof(path), slot, ghost_name, 1))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	slash = strrchr(path, '/');
	slash = (slash != NULL) ? slash + 1 : path;
	{
		const size_t dir_length = (size_t)(slash - path);
		const size_t name_length = strlen(slash);
		memcpy(temp_path, path, dir_length);
		temp_path[dir_length] = '~';
		memcpy(temp_path + dir_length + 1, slash, name_length + 1);
	}

	file = fopen(temp_path, "wb");
	if (file == NULL)
	{
		return NATIVE_MEMCARD_OPEN_FAILED;
	}

	wrote_header = fwrite(header, 1, header_size, file);
	wrote_frames = fwrite(frames, 1, frames_size, file);
	flushed = NativeFs_FlushToDisk(file);
	fclose(file);

	if ((wrote_header != (size_t)header_size) || (wrote_frames != (size_t)frames_size) || !flushed || !NativeFs_Replace(temp_path, path))
	{
		remove(temp_path);
		return NATIVE_MEMCARD_IO_ERROR;
	}

	return NATIVE_MEMCARD_OK;
}

enum NativeMemcardResult NativeMemcard_RemoveReplay(int slot, const char *ghost_name)
{
	char path[NATIVE_MEMCARD_MAX_PATH];

	if (!NativeMemcard_BuildReplayPath(path, sizeof(path), slot, ghost_name, 0))
	{
		return NATIVE_MEMCARD_IO_ERROR;
	}

	if (!NativeMemcard_PathExists(path))
	{
		return NATIVE_MEMCARD_NOT_FOUND;
	}

	return remove(path) == 0 ? NATIVE_MEMCARD_OK : NATIVE_MEMCARD_IO_ERROR;
}
