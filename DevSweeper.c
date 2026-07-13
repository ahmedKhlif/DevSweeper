/*
 * DevSweeper v2.0.0
 * Author  : Ahmed Khlif
 * Purpose : Universal developer junk folder cleaner for Windows
 * License : MIT
 * Build   : gcc -o DevSweeper.exe DevSweeper.c -Wall -Wextra -pedantic -lole32 -lshell32
 */

#define __USE_MINGW_ANSI_STDIO 1   /* Use MinGW's C99-compatible printf family. */
#define _WIN32_WINNT 0x0600
#define UNICODE
#define _UNICODE

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <wchar.h>
#include <string.h>
/* shobjidl.h not needed — pure Win32 only */

#define MAX_PATH_LEN 32768
#define MAX_NAME_LEN 512
#define MAX_VER_LEN 64
#define MAX_ECO_LEN 64
#define HARD_RECURSION_LIMIT 512

/* Age thresholds for color-coding (days) */
#define TARGET_AGE_RECENT 30
#define TARGET_AGE_OLD    180

// Terminal Colors
#define C_RST  L"\x1b[0m"
#define C_RED  L"\x1b[91m"
#define C_GRN  L"\x1b[92m"
#define C_YEL  L"\x1b[93m"
#define C_CYN  L"\x1b[96m"
#define C_GRY  L"\x1b[90m"

typedef struct {
    int id;
    const WCHAR* name;
    const WCHAR* ecosystem;
} EcosystemTarget;

EcosystemTarget TARGETS[] = {
    {1, L"node_modules", L"Node.js / JavaScript"},
    {2, L".venv", L"Python (virtualenv)"},
    {3, L"venv", L"Python (virtualenv)"},
    {4, L"__pycache__", L"Python (bytecode cache)"},
    {5, L"target", L"Rust / Java (Maven / Gradle)"},
    {6, L"vendor", L"Go / PHP (Composer)"},
    {7, L"build", L"General (CMake, Gradle, etc.)"},
    {8, L"dist", L"General (bundlers)"},
    {9, L".gradle", L"Android / Gradle cache"},
    {10, L".cargo\\registry", L"Rust (crate cache)"}
};
int NUM_TARGETS = sizeof(TARGETS) / sizeof(TARGETS[0]);

typedef struct {
    WCHAR fullPath[MAX_PATH_LEN];
    WCHAR parentPath[MAX_PATH_LEN];
    WCHAR projectName[MAX_NAME_LEN];
    WCHAR projectVersion[MAX_VER_LEN];
    ULONGLONG sizeBytes;
    int ageDays;
    BOOL hasGit;
    BOOL isCloudSynced;
    WCHAR ecosystem[MAX_ECO_LEN];
    BOOL selected;
    unsigned int originalIndex;    /* position in displayed table */
    WCHAR status[32]; /* Deleted / Failed / Skipped / NotSelected */
} ScanEntry;

// Globals
ScanEntry* g_entries = NULL;
size_t g_entryCount = 0;
size_t g_entryCapacity = 0;

BOOL cfg_dryRun = FALSE;
BOOL cfg_auto = FALSE;
BOOL cfg_exportCsv = FALSE;
int cfg_maxDepth = -1;
WCHAR cfg_scanRoot[MAX_PATH_LEN] = {0};
WCHAR cfg_targetName[MAX_NAME_LEN] = {0};

WCHAR g_cloudPaths[3][MAX_PATH_LEN] = {0};
int g_cloudPathCount = 0;
WCHAR** g_blacklist = NULL;
int g_blacklistCount = 0;

EcosystemTarget* g_activeTargets = NULL;
int g_activeTargetCount = 0;

ULONGLONG g_totalSize = 0;

void AddBlacklist(const WCHAR* name) {
    g_blacklist = (WCHAR**)realloc(g_blacklist, (g_blacklistCount + 1) * sizeof(WCHAR*));
    g_blacklist[g_blacklistCount++] = _wcsdup(name);
}

void InitBlacklist() {
    AddBlacklist(L"Windows");
    AddBlacklist(L"Program Files");
    AddBlacklist(L"Program Files (x86)");
    AddBlacklist(L"$Recycle.Bin");
    AddBlacklist(L"AppData\\Local\\Temp");
}

/* Enable ANSI Escape Codes */
void EnableANSI() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    if (hOut == INVALID_HANDLE_VALUE) return;
    if (GetConsoleMode(hOut, &dwMode)) {
        dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        SetConsoleMode(hOut, dwMode);
    }
}

/* Debug log: append one line per event so we can see where Explorer-runs crash */
static FILE* g_debug = NULL;
void DebugInit() {
    g_debug = _wfopen(L"DevSweeper_debug.log", L"a");
}
void DebugLog(const char* msg) {
    if (!g_debug) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(g_debug, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, msg);
    fflush(g_debug);
}
void DebugClose() {
    if (g_debug) { fclose(g_debug); g_debug = NULL; }
}

/* SECTION 1 — STARTUP */
void PrintBanner() {
    wprintf(L"%ls  ___          ___\n", C_GRN);
    wprintf(L" |   \\ _____ _/ __|_ __ _____ ___ _ __ ___ _ _\n");
    wprintf(L" | |) / -_) V / \\__ \\ V  V / -_) -_) '_ \\ -_) '_|\n");
    wprintf(L" |___/\\___|\\_/|___/\\_/\\_/\\___\\___| .__/___|_|\n");
    wprintf(L"                                 |_|\n");
    wprintf(L"%ls\n", C_RST);
    wprintf(L"%lsVersion  : 2.0.0\n", C_GRY);
    wprintf(L"Author   : Ahmed Khlif\n");
    wprintf(L"Tagline  : \"Reclaim your disk. Destroy the junk.\"\n");
    wprintf(L"%ls\n", C_RST);
}

void CheckAdmin() {
    BOOL isAdmin = FALSE;
    PSID adminGroup;
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(NULL, adminGroup, &isAdmin);
        FreeSid(adminGroup);
    }
    if (!isAdmin) {
        wprintf(L"%ls[!] Running without Administrator rights.\n    Some protected folders may be skipped.%ls\n\n", C_YEL, C_RST);
    }
}

void DetectCloudSync() {
    WCHAR profile[MAX_PATH_LEN];
    if (GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH_LEN)) {
        WCHAR test[MAX_PATH_LEN];
        
        swprintf(test, MAX_PATH_LEN, L"%ls\\OneDrive", profile);
        if (GetFileAttributesW(test) != INVALID_FILE_ATTRIBUTES) {
            wcscpy(g_cloudPaths[g_cloudPathCount++], test);
        }

        swprintf(test, MAX_PATH_LEN, L"%ls\\Dropbox", profile);
        if (GetFileAttributesW(test) != INVALID_FILE_ATTRIBUTES) {
            wcscpy(g_cloudPaths[g_cloudPathCount++], test);
        }

        swprintf(test, MAX_PATH_LEN, L"%ls\\Google Drive", profile);
        if (GetFileAttributesW(test) != INVALID_FILE_ATTRIBUTES) {
            wcscpy(g_cloudPaths[g_cloudPathCount++], test);
        }
    }
}

void NormalizeInputW(WCHAR* buf) {
    buf[wcscspn(buf, L"\r\n")] = L'\0';
    if (buf[0] == 0xFEFF) {
        memmove(buf, buf + 1, (wcslen(buf) + 1) * sizeof(WCHAR));
    }
    if (buf[0] == 0x00EF && buf[1] == 0x00BB && buf[2] == 0x00BF) {
        memmove(buf, buf + 3, (wcslen(buf + 3) + 1) * sizeof(WCHAR));
    }
    while (buf[0] == L' ' || buf[0] == L'\t') {
        memmove(buf, buf + 1, (wcslen(buf) + 1) * sizeof(WCHAR));
    }
    size_t len = wcslen(buf);
    while (len > 0 && (buf[len - 1] == L' ' || buf[len - 1] == L'\t')) {
        buf[--len] = L'\0';
    }
}

void NormalizeInputA(char* buf) {
    buf[strcspn(buf, "\r\n")] = '\0';
    if ((unsigned char)buf[0] == 0xEF &&
        (unsigned char)buf[1] == 0xBB &&
        (unsigned char)buf[2] == 0xBF) {
        memmove(buf, buf + 3, strlen(buf + 3) + 1);
    }
}

/* Safe wide-char input from both consoles and redirected byte streams. */
BOOL SafeInputW(WCHAR* buf, int n) {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    BOOL isConsole = hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &mode);

    if (isConsole) {
        if (!fgetws(buf, n, stdin)) {
            buf[0] = L'\0';
            return FALSE;
        }
        NormalizeInputW(buf);
        return TRUE;
    }

    int byteCount = n * 4;
    char* mb = (char*)malloc((size_t)byteCount);
    if (!mb) {
        buf[0] = L'\0';
        return FALSE;
    }

    if (!fgets(mb, byteCount, stdin)) {
        free(mb);
        buf[0] = L'\0';
        return FALSE;
    }

    NormalizeInputA(mb);
    if (!MultiByteToWideChar(CP_UTF8, 0, mb, -1, buf, n)) {
        MultiByteToWideChar(CP_ACP, 0, mb, -1, buf, n);
    }
    free(mb);
    NormalizeInputW(buf);
    return TRUE;
}

BOOL JoinPath(WCHAR* out, size_t outLen, const WCHAR* base, const WCHAR* child) {
    size_t baseLen = wcslen(base);
    size_t childLen = wcslen(child);
    BOOL needsSlash = baseLen > 0 && base[baseLen - 1] != L'\\' && base[baseLen - 1] != L'/';
    size_t totalLen = baseLen + (needsSlash ? 1 : 0) + childLen;

    if (totalLen + 1 > outLen) {
        out[0] = L'\0';
        return FALSE;
    }

    wcscpy(out, base);
    if (needsSlash) wcscat(out, L"\\");
    wcscat(out, child);
    return TRUE;
}

/* SECTION 2 — CONFIGURATION */
void ConfigDrives() {
    if (cfg_scanRoot[0] != L'\0') return; // from CLI
    
    DWORD stdinType = GetFileType(GetStdHandle(STD_INPUT_HANDLE));
    BOOL hasStdin = (stdinType == FILE_TYPE_CHAR || stdinType == FILE_TYPE_PIPE);
    
    DWORD dMask = GetLogicalDrives();
    wprintf(L"Detected Drives:\n");
    for (int i = 0; i < 26; i++) {
        if (dMask & (1 << i)) {
            WCHAR root[4] = { (WCHAR)(L'A' + i), L':', L'\\', L'\0' };
            UINT type = GetDriveTypeW(root);
            if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE) {
                wprintf(L"  - %ls\n", root);
            }
        }
    }
    
    wprintf(L"\nScan all drives? (yes) or enter a specific path (e.g. C:\\, Enter = current folder): ");
    WCHAR input[MAX_PATH_LEN];
    if (hasStdin && SafeInputW(input, MAX_PATH_LEN) && input[0] != L'\0' && _wcsicmp(input, L"yes") != 0 && _wcsicmp(input, L"y") != 0) {
        wcscpy(cfg_scanRoot, input);
    } else {
        wcscpy(cfg_scanRoot, L".");
    }
}

void ConfigEcosystems() {
    if (cfg_targetName[0] != L'\0') {
        g_activeTargets = (EcosystemTarget*)malloc(sizeof(EcosystemTarget));
        g_activeTargets[0].id = 99;
        g_activeTargets[0].name = cfg_targetName;
        g_activeTargets[0].ecosystem = L"Custom";
        g_activeTargetCount = 1;
        return;
    }

    wprintf(L"\nTarget Ecosystems:\n");
    for (int i = 0; i < NUM_TARGETS; i++) {
        wprintf(L"  [%d] %-15ls -> %ls\n", TARGETS[i].id, TARGETS[i].name, TARGETS[i].ecosystem);
    }
    wprintf(L"  [A] Select ALL\n  [N] Cancel\n");
    
    wprintf(L"Select (e.g. 1,3,5 or A): ");
    WCHAR input[256];
    if (!SafeInputW(input, 256)) exit(0);
    if (_wcsicmp(input, L"n") == 0) exit(0);
    
    if (_wcsicmp(input, L"a") == 0 || _wcsicmp(input, L"all") == 0 || input[0] == L'\0') {
            g_activeTargetCount = NUM_TARGETS;
            g_activeTargets = (EcosystemTarget*)malloc(NUM_TARGETS * sizeof(EcosystemTarget));
            memcpy(g_activeTargets, TARGETS, NUM_TARGETS * sizeof(EcosystemTarget));
        } else {
            g_activeTargets = (EcosystemTarget*)malloc(NUM_TARGETS * sizeof(EcosystemTarget));
            WCHAR* context = NULL;
            WCHAR* token = wcstok_s(input, L",", &context);
            while (token) {
                int id = _wtoi(token);
                for (int i = 0; i < NUM_TARGETS; i++) {
                    if (TARGETS[i].id == id) {
                        g_activeTargets[g_activeTargetCount++] = TARGETS[i];
                        break;
                    }
                }
                token = wcstok_s(NULL, L",", &context);
            }
        }
    if (g_activeTargetCount == 0) {
        wprintf(L"%ls[!] No valid ecosystem target was selected.%ls\n", C_YEL, C_RST);
        exit(0);
    }
}

void ConfigScanOptions() {
    if (cfg_maxDepth == -1) {
        wprintf(L"Maximum scan depth? (default: unlimited, press Enter to skip): ");
        WCHAR input[64];
        if (SafeInputW(input, 64) && input[0] != L'\0') {
            cfg_maxDepth = _wtoi(input);
        }
    }
    wprintf(L"Skip folders containing these names? (comma list, or Enter to skip): ");
    WCHAR input[1024];
    if (SafeInputW(input, 1024)) {
        input[wcscspn(input, L"\r\n")] = L'\0';
        WCHAR* context = NULL;
        WCHAR* token = wcstok_s(input, L",", &context);
        while (token) {
            // trim
            while (*token == L' ') token++;
            if (*token) AddBlacklist(token);
            token = wcstok_s(NULL, L",", &context);
        }
    }
}

/* SECTION 3 — SCAN ENGINE */
BOOL IsBlacklisted(const WCHAR* path) {
    for (int i = 0; i < g_blacklistCount; i++) {
        if (wcsstr(path, g_blacklist[i]) != NULL) return TRUE;
    }
    return FALSE;
}

ULONGLONG GetFolderSize(const WCHAR* path, int depth) {
    if (depth > HARD_RECURSION_LIMIT) return 0;
    
    WIN32_FIND_DATAW fd;
    WCHAR searchPath[MAX_PATH_LEN];
    if (!JoinPath(searchPath, MAX_PATH_LEN, path, L"*")) return 0;
    HANDLE hFind = FindFirstFileW(searchPath, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;
    
    ULONGLONG size = 0;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        
        WCHAR full[MAX_PATH_LEN];
        if (!JoinPath(full, MAX_PATH_LEN, path, fd.cFileName)) continue;
        
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            size += GetFolderSize(full, depth + 1);
        } else {
            ULARGE_INTEGER s;
            s.LowPart = fd.nFileSizeLow;
            s.HighPart = fd.nFileSizeHigh;
            size += s.QuadPart;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return size;
}

void ExtractNodeMetadata(const WCHAR* parentDir, WCHAR* outName, WCHAR* outVersion) {
    WCHAR pkgPath[MAX_PATH_LEN];
    if (!JoinPath(pkgPath, MAX_PATH_LEN, parentDir, L"package.json")) return;
    outName[0] = L'\0';
    outVersion[0] = L'\0';
    
    FILE* f = _wfopen(pkgPath, L"r");
    if (!f) return;
    
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "\"name\"")) {
            char* start = strchr(line, ':');
            if (start) {
                start = strchr(start, '"');
                if (start++) {
                    char* end = strchr(start, '"');
                    if (end) *end = '\0';
                    MultiByteToWideChar(CP_UTF8, 0, start, -1, outName, MAX_NAME_LEN);
                }
            }
        } else if (strstr(line, "\"version\"")) {
            char* start = strchr(line, ':');
            if (start) {
                start = strchr(start, '"');
                if (start++) {
                    char* end = strchr(start, '"');
                    if (end) *end = '\0';
                    MultiByteToWideChar(CP_UTF8, 0, start, -1, outVersion, MAX_VER_LEN);
                }
            }
        }
        if (outName[0] && outVersion[0]) break;
    }
    fclose(f);
}

void ScanDirectory(const WCHAR* path, int currentDepth) {
    if (currentDepth > HARD_RECURSION_LIMIT) {
        DebugLog("ScanDirectory: HARD_RECURSION_LIMIT hit");
        return;
    }
    if (cfg_maxDepth != -1 && currentDepth > cfg_maxDepth) return;
    if (IsBlacklisted(path)) return;

    // Live Spinner
    static int spinnerIdx = 0;
    const WCHAR spinner[] = L"|/-\\";
    WCHAR truncPath[61];
    if (wcslen(path) > 60) {
        swprintf(truncPath, 61, L"...%ls", path + wcslen(path) - 57);
    } else {
        wcscpy(truncPath, path);
    }
    wprintf(L"\rScanning... %c   %-60ls", spinner[spinnerIdx++ % 4], truncPath);

    WIN32_FIND_DATAW fd;
    WCHAR searchPath[MAX_PATH_LEN];
    if (!JoinPath(searchPath, MAX_PATH_LEN, path, L"*")) return;
    HANDLE hFind = FindFirstFileW(searchPath, &fd);
    
    if (hFind == INVALID_HANDLE_VALUE) return;
    
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;

        WCHAR full[MAX_PATH_LEN];
        if (!JoinPath(full, MAX_PATH_LEN, path, fd.cFileName)) continue;

        BOOL matched = FALSE;
        for (int i = 0; i < g_activeTargetCount; i++) {
            if (_wcsicmp(fd.cFileName, g_activeTargets[i].name) == 0) {
                matched = TRUE;
                // Add to entries
                if (g_entryCount == g_entryCapacity) {
                    g_entryCapacity = g_entryCapacity == 0 ? 10 : g_entryCapacity * 2;
                    g_entries = (ScanEntry*)realloc(g_entries, g_entryCapacity * sizeof(ScanEntry));
                }
                ScanEntry* e = &g_entries[g_entryCount++];
                memset(e, 0, sizeof(ScanEntry));
                wcscpy(e->fullPath, full);
                wcscpy(e->parentPath, path);
                wcscpy(e->ecosystem, g_activeTargets[i].ecosystem);
                wcscpy(e->status, L"NotSelected");

                e->sizeBytes = GetFolderSize(full, 0);
                g_totalSize += e->sizeBytes;

                if (_wcsicmp(fd.cFileName, L"node_modules") == 0) {
                    ExtractNodeMetadata(path, e->projectName, e->projectVersion);
                }

                // Check .git
                WCHAR git[MAX_PATH_LEN];
                JoinPath(git, MAX_PATH_LEN, path, L".git");
                e->hasGit = (GetFileAttributesW(git) != INVALID_FILE_ATTRIBUTES);

                // Check cloud
                e->isCloudSynced = FALSE;
                for (int c = 0; c < g_cloudPathCount; c++) {
                    if (_wcsnicmp(full, g_cloudPaths[c], wcslen(g_cloudPaths[c])) == 0) {
                        e->isCloudSynced = TRUE; break;
                    }
                }

                // Age calculation
                SYSTEMTIME st;
                GetSystemTime(&st);
                FILETIME ftNow;
                SystemTimeToFileTime(&st, &ftNow);
                ULARGE_INTEGER tNow, tFile;
                tNow.LowPart = ftNow.dwLowDateTime; tNow.HighPart = ftNow.dwHighDateTime;
                tFile.LowPart = fd.ftLastWriteTime.dwLowDateTime; tFile.HighPart = fd.ftLastWriteTime.dwHighDateTime;
                e->ageDays = (int)((tNow.QuadPart - tFile.QuadPart) / 10000000ULL / 86400ULL);

                break;
            }
        }

        if (!matched) {
            ScanDirectory(full, currentDepth + 1);
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

/* SECTION 4 — RESULTS TABLE */
int CompareSizeDesc(const void* a, const void* b) {
    return ((ScanEntry*)b)->sizeBytes > ((ScanEntry*)a)->sizeBytes ? 1 : -1;
}
int CompareAgeDesc(const void* a, const void* b) {
    return ((ScanEntry*)b)->ageDays - ((ScanEntry*)a)->ageDays;
}
int CompareEco(const void* a, const void* b) {
    return wcscmp(((ScanEntry*)a)->ecosystem, ((ScanEntry*)b)->ecosystem);
}
int CompareOrig(const void* a, const void* b) {
    return ((ScanEntry*)a)->originalIndex - ((ScanEntry*)b)->originalIndex;
}

void PrintFormatSize(ULONGLONG b, WCHAR* outStr) {
    double mb = (double)b / (1024.0 * 1024.0);
    if (mb >= 1024.0) swprintf(outStr, 32, L"%.2f GB", mb / 1024.0);
    else swprintf(outStr, 32, L"%.1f MB", mb);
}

void PrintTable() {
    wprintf(L"\r%80ls\r", L" "); // Clear spinner
    if (g_entryCount == 0) {
        wprintf(L"%ls✓ No junk folders found. Your disk is clean!%ls\n", C_GRN, C_RST);
        exit(0);
    }
    
    wprintf(L"┌────┬──────────────────────────────────┬───────────┬──────────┬────────┬─────────────┐\n");
    wprintf(L"│  # │ Project Path                     │ Ecosystem │    Size  │  Age   │ Flags       │\n");
    wprintf(L"├────┼──────────────────────────────────┼───────────┼──────────┼────────┼─────────────┤\n");
    
    for (size_t i = 0; i < g_entryCount; i++) {
        g_entries[i].originalIndex = i + 1;
        WCHAR truncPath[33];
        if (wcslen(g_entries[i].parentPath) > 32) swprintf(truncPath, 33, L"...%ls", g_entries[i].parentPath + wcslen(g_entries[i].parentPath) - 29);
        else swprintf(truncPath, 33, L"%-32ls", g_entries[i].parentPath);
        
        WCHAR truncEco[10];
        swprintf(truncEco, 10, L"%-9ls", g_entries[i].ecosystem);
        
        WCHAR szStr[16];
        PrintFormatSize(g_entries[i].sizeBytes, szStr);
        
        // Age Color
        const WCHAR* ageCol = C_GRY;
        if (g_entries[i].ageDays < TARGET_AGE_RECENT) ageCol = C_GRN;
        else if (g_entries[i].ageDays > TARGET_AGE_OLD) ageCol = C_RED;
        else ageCol = C_YEL;

        WCHAR flags[32] = {0};
        if (g_entries[i].isCloudSynced) wcscat(flags, L"[CLOUD]");
        if (g_entries[i].hasGit) wcscat(flags, L"[GIT]"); else wcscat(flags, L"[NO GIT]");

        wprintf(L"│ %2zu │ %-32ls │ %-9ls │ %8ls │%ls %-4d d %ls│ %-11ls │\n",
            i+1, truncPath, truncEco, szStr, ageCol, g_entries[i].ageDays, C_RST, flags);
    }
    wprintf(L"└────┴──────────────────────────────────┴───────────┴──────────┴────────┴─────────────┘\n");
    WCHAR totStr[32]; PrintFormatSize(g_totalSize, totStr);
    wprintf(L" Total found: %zu folders    |    Total size: %ls\n\n", g_entryCount, totStr);

    // Mini Bar Chart
    qsort(g_entries, g_entryCount, sizeof(ScanEntry), CompareSizeDesc);
    wprintf(L"Top 5 largest:\n");
    size_t limit = g_entryCount > 5 ? 5 : g_entryCount;
    double maxSz = (double)g_entries[0].sizeBytes;
    for (size_t i = 0; i < limit; i++) {
        int bars = maxSz > 0 ? (int)(((double)g_entries[i].sizeBytes / maxSz) * 20.0) : 0;
        WCHAR p[21];
        if (wcslen(g_entries[i].parentPath) > 20) swprintf(p, 21, L"...%ls", g_entries[i].parentPath + wcslen(g_entries[i].parentPath) - 17);
        else swprintf(p, 21, L"%-20ls", g_entries[i].parentPath);
        
        WCHAR sStr[16]; PrintFormatSize(g_entries[i].sizeBytes, sStr);
        wprintf(L"%-20ls ", p);
        for(int j=0; j<bars; j++) wprintf(L"█");
        for(int j=bars; j<20; j++) wprintf(L" ");
        wprintf(L" %ls\n", sStr);
    }
    wprintf(L"\n");
}

/* SECTION 5 — INTERACTIVE SELECTION */
void ParseSelection(WCHAR* inStr) {
    for(size_t i=0; i<g_entryCount; i++) g_entries[i].selected = FALSE;

    if (_wcsicmp(inStr, L"all") == 0) {
        for(size_t i=0; i<g_entryCount; i++) g_entries[i].selected = TRUE;
        return;
    }
    if (_wcsicmp(inStr, L"none") == 0 || inStr[0] == L'\0') {
        exit(0);
    }

    WCHAR* ctx = NULL;
    WCHAR* tok = wcstok_s(inStr, L",", &ctx);
    while (tok) {
        if (wcschr(tok, L'-')) {
            int start, end;
            if (swscanf(tok, L"%d-%d", &start, &end) == 2) {
                for (size_t i=0; i<g_entryCount; i++) {
                    if ((int)g_entries[i].originalIndex >= start && (int)g_entries[i].originalIndex <= end)
                        g_entries[i].selected = TRUE;
                }
            }
        } else {
            int id = _wtoi(tok);
            for (size_t i=0; i<g_entryCount; i++) {
                if ((int)g_entries[i].originalIndex == id)
                    g_entries[i].selected = TRUE;
            }
        }
        tok = wcstok_s(NULL, L",", &ctx);
    }
}

void SelectionFlow() {
    if (cfg_auto) {
        wprintf(L"%ls[AUTO MODE] Auto-deleting all found junk in 5 seconds. Press Ctrl+C to abort...%ls\n", C_RED, C_RST);
        Sleep(5000);
        for(size_t i=0; i<g_entryCount; i++) g_entries[i].selected = TRUE;
        return;
    }

    while (1) {
        wprintf(L"Sort by: [1] Size (largest first)  [2] Age (oldest first)\n         [3] Ecosystem  [4] Keep original order\nEnter sort choice (or press Enter): ");
        WCHAR sort[16];
        if (!SafeInputW(sort, 16)) exit(0);
        if (sort[0] != L'\0') {
            int s = _wtoi(sort);
            if (s == 1) qsort(g_entries, g_entryCount, sizeof(ScanEntry), CompareSizeDesc);
            if (s == 2) qsort(g_entries, g_entryCount, sizeof(ScanEntry), CompareAgeDesc);
            if (s == 3) qsort(g_entries, g_entryCount, sizeof(ScanEntry), CompareEco);
            if (s == 4) qsort(g_entries, g_entryCount, sizeof(ScanEntry), CompareOrig);
            PrintTable();
        }

        wprintf(L"Select entries to delete (e.g. 1,3-5,8 | all | none): ");
        WCHAR sel[256];
        if (!SafeInputW(sel, 256)) exit(0);
        ParseSelection(sel);

        int count = 0;
        ULONGLONG tSize = 0;
        for(size_t i=0; i<g_entryCount; i++) {
            if (g_entries[i].selected) { count++; tSize += g_entries[i].sizeBytes; }
        }

        if (count == 0) exit(0);

        wprintf(L"\n══════════════════════════════════════════\n");
        wprintf(L" You selected %d folders for deletion:\n", count);
        wprintf(L"══════════════════════════════════════════\n");
        int idx = 1;
        BOOL warns = FALSE;
        for(size_t i=0; i<g_entryCount; i++) {
            if (g_entries[i].selected) {
                WCHAR sz[16]; PrintFormatSize(g_entries[i].sizeBytes, sz);
                WCHAR warn[32] = {0};
                if (g_entries[i].isCloudSynced) { wcscpy(warn, L"[⚠ CLOUD SYNC]"); warns = TRUE; }
                wprintf(L" %d. %-32ls (%ls) %ls%ls%ls\n", idx++, g_entries[i].fullPath, sz, C_YEL, warn, C_RST);
            }
        }
        wprintf(L"──────────────────────────────────────────\n");
        WCHAR tot[16]; PrintFormatSize(tSize, tot);
        wprintf(L" Total to delete: %ls\n", tot);
        wprintf(L"══════════════════════════════════════════\n");
        if (warns) wprintf(L" %ls[!] Cloud-synced folders are marked ⚠\n     Deleting them may trigger re-uploads.%ls\n\n", C_YEL, C_RST);

        wprintf(L"Proceed with deletion? (yes / no): ");
        WCHAR conf[16];
        if (!SafeInputW(conf, 16)) exit(0);
        if (wcscmp(conf, L"yes") == 0) break;
    }
}

/* SECTION 6 — DELETION ENGINE */
BOOL SafeDeleteDir(const WCHAR* path, int depth) {
    if (depth > HARD_RECURSION_LIMIT) return FALSE;
    WIN32_FIND_DATAW fd;
    WCHAR searchPath[MAX_PATH_LEN];
    if (!JoinPath(searchPath, MAX_PATH_LEN, path, L"*")) return FALSE;
    HANDLE hFind = FindFirstFileW(searchPath, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return FALSE;
    
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;

        WCHAR full[MAX_PATH_LEN];
        if (!JoinPath(full, MAX_PATH_LEN, path, fd.cFileName)) continue;
        
        SetFileAttributesW(full, fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            SafeDeleteDir(full, depth + 1);
        } else {
            DeleteFileW(full);
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    return RemoveDirectoryW(path);
}

void ExecuteDeletion() {
    wprintf(L"\n");
    for(size_t i=0; i<g_entryCount; i++) {
        if (g_entries[i].selected) {
            WCHAR sz[16]; PrintFormatSize(g_entries[i].sizeBytes, sz);
            if (cfg_dryRun) {
                wprintf(L"%ls[DRY RUN]%ls Would delete: %-40ls (freed %ls)\n", C_CYN, C_RST, g_entries[i].fullPath, sz);
                wcscpy(g_entries[i].status, L"Deleted");
            } else {
                if (SafeDeleteDir(g_entries[i].fullPath, 0)) {
                    wprintf(L"%ls[✓] Deleted :%ls %-40ls (freed %ls)\n", C_GRN, C_RST, g_entries[i].fullPath, sz);
                    wcscpy(g_entries[i].status, L"Deleted");
                } else {
                    DWORD err = GetLastError();
                    WCHAR errStr[256];
                    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   NULL, err, 0, errStr, 256, NULL);
                    errStr[wcscspn(errStr, L"\r\n")] = L'\0';
                    wprintf(L"%ls[✗] Failed  :%ls %-40ls (%ls)\n", C_RED, C_RST, g_entries[i].fullPath, errStr);
                    wcscpy(g_entries[i].status, L"Failed");
                }
            }
        }
    }
}

/* SECTION 7 — FINAL REPORT */
ULONGLONG GetFreeDiskSpace(const WCHAR* rootPath) {
    WCHAR drive[4] = { rootPath[0], L':', L'\\', L'\0' };
    ULARGE_INTEGER freeBytesEnv, totalBytes, freeBytes;
    if (GetDiskFreeSpaceExW(drive, &freeBytesEnv, &totalBytes, &freeBytes)) {
        return freeBytes.QuadPart;
    }
    return 0;
}

void WriteLog(ULONGLONG spaceFreed) {
    FILE* f = _wfopen(L"DevSweeper_log.txt", L"a");
    if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fwprintf(f, L"=== Run Date: %04d-%02d-%02d %02d:%02d:%02d ===\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    fwprintf(f, L"Scan Root: %ls\n", cfg_scanRoot[0] ? cfg_scanRoot : L"ALL");
    for(size_t i=0; i<g_entryCount; i++) {
        WCHAR sz[16]; PrintFormatSize(g_entries[i].sizeBytes, sz);
        fwprintf(f, L"[%ls] %ls (%ls, %d days)\n", g_entries[i].status, g_entries[i].fullPath, sz, g_entries[i].ageDays);
    }
    WCHAR fs[16]; PrintFormatSize(spaceFreed, fs);
    fwprintf(f, L"Total Space Freed: %ls\n\n", fs);
    fclose(f);
}

void WriteCSV() {
    FILE* f = _wfopen(L"DevSweeper_results.csv", L"w");
    if (!f) return;
    fwprintf(f, L"Path,Ecosystem,SizeMB,AgeDays,HasGit,IsCloud,Status\n");
    for(size_t i=0; i<g_entryCount; i++) {
        double mb = g_entries[i].sizeBytes / (1024.0*1024.0);
        fwprintf(f, L"\"%ls\",%ls,%.2f,%d,%ls,%ls,%ls\n",
            g_entries[i].fullPath, g_entries[i].ecosystem, mb, g_entries[i].ageDays,
            g_entries[i].hasGit ? L"TRUE" : L"FALSE", g_entries[i].isCloudSynced ? L"TRUE" : L"FALSE",
            g_entries[i].status);
    }
    fclose(f);
}

void FinalReport(double scanDur, double delDur, ULONGLONG initialFreeSpace) {
    int delCount=0, failCount=0, skipCount=0;
    ULONGLONG spaceFreed = 0;
    for(size_t i=0; i<g_entryCount; i++) {
        if (wcscmp(g_entries[i].status, L"Deleted")==0) { delCount++; spaceFreed += g_entries[i].sizeBytes; }
        else if (wcscmp(g_entries[i].status, L"Failed")==0) failCount++;
        else skipCount++;
    }

    ULONGLONG finalFreeSpace = GetFreeDiskSpace(g_entries[0].fullPath); 
    LONGLONG realDelta = cfg_dryRun ? 0 : (finalFreeSpace - initialFreeSpace);
    
    WCHAR fStr[16]; PrintFormatSize(spaceFreed, fStr);
    WCHAR dStr[16]; 
    if (realDelta < 0) wcscpy(dStr, L"0 MB");
    else PrintFormatSize(realDelta, dStr);

    wprintf(L"\n╔══════════════════════════════════════════╗\n");
    wprintf(L"║         DevSweeper — Mission Complete    ║\n");
    wprintf(L"║              by Ahmed Khlif              ║\n");
    wprintf(L"╠══════════════════════════════════════════╣\n");
    wprintf(L"║  Junk folders found   : %-16zu ║\n", g_entryCount);
    wprintf(L"║  Folders deleted      : %-16d ║\n", delCount);
    wprintf(L"║  Folders failed       : %-16d ║\n", failCount);
    wprintf(L"║  Folders skipped      : %-16d ║\n", skipCount);
    wprintf(L"║  Space freed          : %-16ls ║\n", fStr);
    wprintf(L"║  Real free space delta: +%-15ls ║\n", dStr);
    wprintf(L"║  Scan duration        : %-6.2f seconds   ║\n", scanDur);
    wprintf(L"║  Delete duration      : %-6.2f seconds   ║\n", delDur);
    wprintf(L"╠══════════════════════════════════════════╣\n");

    const int catPhotoKB = 300;
    int catPhotos = (int)(spaceFreed / 1024 / catPhotoKB);
    
    if (spaceFreed < 100 * 1024 * 1024ULL) {
        wprintf(L"║  \"Not bad — keep going!\"               ║\n");
    } else if (spaceFreed < 1000 * 1024 * 1024ULL) {
        wprintf(L"║  \"Solid cleanup!\"                      ║\n");
    } else if (spaceFreed < 10ULL * 1024 * 1024 * 1024ULL) {
        WCHAR catMsg[64];
        swprintf(catMsg, 64, L"║  \"Freed enough space for %d cat photos. 🐱\" ║\n", catPhotos);
        wprintf(catMsg); // Adjust alignment manually in a real app
    } else {
        wprintf(L"║  \"LEGENDARY. Your disk thanks you.\"      ║\n");
    }
    wprintf(L"╚══════════════════════════════════════════╝\n");

    WriteLog(spaceFreed);
    if (cfg_exportCsv) WriteCSV();
}

/* SECTION 8/9 — MAIN & CLI */
int main(void) {
    /* Get wide-char arguments without needing wmain or -municode */
    int argc = 0;
    WCHAR** argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    /* With __USE_MINGW_ANSI_STDIO, wide strings are formatted with %ls.
     * SetConsoleOutputCP(CP_UTF8) ensures the terminal renders Unicode correctly.
     * Do NOT use _setmode(_O_U8TEXT) — it conflicts with MinGW's own stdio path. */
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    DebugInit();
    DebugLog("main: start");

    EnableANSI();
    PrintBanner();
    CheckAdmin();
    DetectCloudSync();
    InitBlacklist();

    for (int i=1; i<argc; i++) {
        if (_wcsicmp(argv[i], L"--dry-run") == 0) cfg_dryRun = TRUE;
        else if (_wcsicmp(argv[i], L"--auto") == 0) cfg_auto = TRUE;
        else if (_wcsicmp(argv[i], L"--export-csv") == 0) cfg_exportCsv = TRUE;
        else if (_wcsicmp(argv[i], L"--depth") == 0 && i+1 < argc) cfg_maxDepth = _wtoi(argv[++i]);
        else if (_wcsicmp(argv[i], L"--path") == 0 && i+1 < argc) wcscpy(cfg_scanRoot, argv[++i]);
        else if (_wcsicmp(argv[i], L"--target") == 0 && i+1 < argc) wcscpy(cfg_targetName, argv[++i]);
        else if (_wcsicmp(argv[i], L"--help") == 0) {
            wprintf(L"Usage: DevSweeper.exe [options]\n");
            wprintf(L"  --dry-run       Simulate without deletion.\n");
            wprintf(L"  --auto          Non-interactive delete everything.\n");
            wprintf(L"  --export-csv    Export results to CSV.\n");
            wprintf(L"  --depth N       Set maximum scan depth.\n");
            wprintf(L"  --path \"X:\\\"  Set Root path.\n");
            wprintf(L"  --target \"name\" Scan specific target.\n");
            return 0;
        }
    }

    ConfigDrives();
    DebugLog("main: after ConfigDrives");
    ConfigEcosystems();
    DebugLog("main: after ConfigEcosystems");
    ConfigScanOptions();
    DebugLog("main: after ConfigScanOptions");

    LARGE_INTEGER freq, t1, t2, t3, t4;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t1);

    if (wcscmp(cfg_scanRoot, L"ALL") == 0) {
        DWORD dMask = GetLogicalDrives();
        for (int i = 0; i < 26; i++) {
            if (dMask & (1 << i)) {
                WCHAR root[4] = { (WCHAR)(L'A' + i), L':', L'\\', L'\0' };
                if (GetDriveTypeW(root) == DRIVE_FIXED) ScanDirectory(root, 0);
            }
        }
    } else {
        ScanDirectory(cfg_scanRoot, 0);
    }

    QueryPerformanceCounter(&t2);
    double scanDur = (double)(t2.QuadPart - t1.QuadPart) / freq.QuadPart;
    DebugLog("main: after scan");

    if (g_entryCount == 0) DebugLog("main: scan found 0 entries");
    else DebugLog("main: scan found entries");

    PrintTable();
    DebugLog("main: after PrintTable");
    SelectionFlow();
    DebugLog("main: after SelectionFlow");

    ULONGLONG initialFree = 0;
    if (g_entryCount > 0) initialFree = GetFreeDiskSpace(g_entries[0].fullPath);

    QueryPerformanceCounter(&t3);
    ExecuteDeletion();
    QueryPerformanceCounter(&t4);
    double delDur = (double)(t4.QuadPart - t3.QuadPart) / freq.QuadPart;
    DebugLog("main: after ExecuteDeletion");

    FinalReport(scanDur, delDur, initialFree);
    DebugLog("main: after FinalReport");

    // Cleanup
    free(g_entries);
    for(int i=0; i<g_blacklistCount; i++) free(g_blacklist[i]);
    free(g_blacklist);
    if (g_activeTargets != TARGETS && g_activeTargets != NULL && cfg_targetName[0] == L'\0') free(g_activeTargets);
    LocalFree(argv);
    DebugLog("main: exit");

    DebugClose();

    wprintf(L"\nPress Enter to exit...");
    fflush(stdout);
    { WCHAR dummy[4]; fgetws(dummy, 4, stdin); }

    return 0;
}

