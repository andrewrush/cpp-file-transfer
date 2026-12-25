// Прогресс-бар для Windows.
// На Linux используется src/progress.c (библиотека libprogress.so, загружается через dlopen),
// а здесь — своя реализация: строка прогресса с полосой, процентом, объёмом и скоростью.
#include "progress.h"

#ifdef _WIN32

#include <windows.h>
#include <stdio.h>
#include <wchar.h>

#define BAR_WIDTH 30
#define LINE_MAX 160

static int g_inited = 0;
static int g_console_api = 0;   // вывод идёт в консоль: рисуем через WriteConsoleW (Unicode)
static HANDLE g_console = INVALID_HANDLE_VALUE;
static ULONGLONG g_start_tick = 0;
static ULONGLONG g_last_draw = 0;
static int g_last_percent = -1;
static int g_finished = 0;
static int g_max_len = 0;       // самая длинная напечатанная строка — чтобы затирать хвост

static void init_once(void) {
    if (g_inited) return;
    g_inited = 1;
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && h != NULL && GetConsoleMode(h, &mode)) {
        g_console = h;
        g_console_api = 1;
    }
}

static void fmt_size(char* out, size_t n, double bytes) {
    if (bytes < 1024.0) {
        snprintf(out, n, "%.0f B", bytes);
    } else if (bytes < 1024.0 * 1024.0) {
        snprintf(out, n, "%.1f KiB", bytes / 1024.0);
    } else if (bytes < 1024.0 * 1024.0 * 1024.0) {
        snprintf(out, n, "%.2f MiB", bytes / (1024.0 * 1024.0));
    } else {
        snprintf(out, n, "%.2f GiB", bytes / (1024.0 * 1024.0 * 1024.0));
    }
}

void print_progress(long long transferred, long long total) {
    init_once();
    if (g_finished) return;

    ULONGLONG now = GetTickCount64();
    if (g_start_tick == 0) g_start_tick = now;

    int unknown = (total <= 0);
    int percent = 0;
    if (!unknown) {
        percent = (int)((transferred * 100) / total);
        if (percent > 100) percent = 100;
        if (percent < 0) percent = 0;
    }
    int done = (!unknown && transferred >= total);

    // на быстрых передачах не перерисовываем чаще, чем меняется процент (и не чаще 60 мс)
    if (!done && transferred > 0 && percent == g_last_percent && now - g_last_draw < 60) return;
    if (!done && transferred == 0 && g_last_percent == 0) return;

    int filled = unknown ? 0 : (percent * BAR_WIDTH + 50) / 100;
    if (filled > BAR_WIDTH) filled = BAR_WIDTH;

    char cur[32], tot[32], spd[32];
    fmt_size(cur, sizeof(cur), (double)transferred);
    fmt_size(tot, sizeof(tot), (double)total);

    const char* spd_suffix = "";
    if (now > g_start_tick) {
        double secs = (double)(now - g_start_tick) / 1000.0;
        if (secs >= 0.15 || done) {
            fmt_size(spd, sizeof(spd), (double)transferred / secs);
            spd_suffix = "/s";
        } else {
            spd[0] = '\0';
        }
    } else {
        spd[0] = '\0';
    }

    if (g_console_api) {
        wchar_t line[LINE_MAX];
        int pos = 0;
        line[pos++] = L'[';
        for (int i = 0; i < BAR_WIDTH; ++i) line[pos++] = (i < filled) ? L'\u2588' : L'\u2591';
        line[pos++] = L']';
        line[pos++] = L' ';
        int n;
        if (unknown) {
            n = swprintf(line + pos, LINE_MAX - pos, L"??  %hs", cur);
        } else {
            n = swprintf(line + pos, LINE_MAX - pos, L"%3d%%  %hs / %hs", percent, cur, tot);
        }
        if (n > 0) pos += n;
        if (spd[0]) {
            n = swprintf(line + pos, LINE_MAX - pos, L"  %hs%hs", spd, spd_suffix);
            if (n > 0) pos += n;
        }
        if (pos < 1) pos = 1;
        if (pos < g_max_len) {
            while (pos < g_max_len && pos < LINE_MAX - 1) line[pos++] = L' ';
        }
        g_max_len = pos;
        wchar_t head = L'\r';
        DWORD written = 0;
        WriteConsoleW(g_console, &head, 1, &written, NULL);
        WriteConsoleW(g_console, line, (DWORD)pos, &written, NULL);
    } else {
        // вывод перенаправлен (файл/канал) — простая ASCII-полоса без Unicode
        char line[LINE_MAX];
        int pos = 0;
        line[pos++] = '[';
        for (int i = 0; i < BAR_WIDTH; ++i) line[pos++] = (i < filled) ? '#' : '-';
        line[pos++] = ']';
        line[pos++] = ' ';
        if (unknown) {
            pos += snprintf(line + pos, LINE_MAX - pos, "??%%  %s", cur);
        } else {
            pos += snprintf(line + pos, LINE_MAX - pos, "%3d%%  %s / %s", percent, cur, tot);
        }
        if (spd[0]) {
            pos += snprintf(line + pos, LINE_MAX - pos, "  %s%s", spd, spd_suffix);
        }
        if (pos < g_max_len) {
            while (pos < g_max_len && pos < LINE_MAX - 1) line[pos++] = ' ';
        }
        g_max_len = pos;
        line[pos] = '\0';
        printf("\r%s", line);
        fflush(stdout);
    }

    g_last_percent = percent;
    g_last_draw = now;
    if (done) g_finished = 1;
}

#endif // _WIN32
