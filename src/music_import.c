/*
 * The user's music as Xbox soundtracks.
 *
 * On the console the dashboard copied CDs to the hard disk and every game could play them: TDATA\fffe0000\music\ST.DB
 * lists them, <hi16 of the id>\<id>.WMA are the songs. The game reads both itself (NHL 2K5's 0x27662C, 0x2766E3, 0x27690B) and
 * decodes the WMA. This makes them from a folder: music\<soundtrack>\<song>.<mp3...>; loose songs are "My Music".
 *
 * ST.DB: 512-byte sectors, little-endian.
 *   0       {1, soundtracks, next soundtrack id, ids[100]}
 *   1..100  soundtrack {0x21371, id, songs, group numbers[84], length ms, name[32]}
 *   101..   group {0x31073, soundtrack id, number in the soundtrack, 0, song ids[6], lengths ms[6], names[6][32]}
 *
 * import.txt beside ST.DB keeps every song's id: only new files are converted, and the lists stay in the order of
 * the ids, new songs last. The game remembers a chosen song by its place in the list, not by its id. A ST.DB without it (copied from a console) is left alone.
 */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_TRACKS 100      /* soundtracks: the size of the header's list */
#define BAD 1               /* import.txt: the length of a file that cannot be used */
#define MAX_SONGS  500      /* songs in one: 84 groups of 6 hold 504 */

typedef struct {
    wchar_t rel[MAX_PATH];      /* path below the music folder */
    wchar_t name[32];
    uint32_t id, ms;
    uint64_t size, time;
    int convert;                /* 1: needs converting, -1: cannot be used */
} Song;

typedef struct { wchar_t name[MAX_PATH]; uint32_t id; Song *songs; int count; } Track;

typedef struct { wchar_t rel[MAX_PATH]; uint32_t id, ms; uint64_t size, time; } Old;

static wchar_t s_src[MAX_PATH], s_dst[MAX_PATH];
static Track s_tracks[MAX_TRACKS];
static int s_ntracks;
static Old *s_old;
static int s_nold;
static uint32_t s_next_track = 1;

static Song **s_jobs;
static int s_njobs;
static volatile LONG s_next, s_done, s_cancel;

/* ── finding the songs ── */

static int is_song(const wchar_t *f)
{
    static const wchar_t *const ext[] = {L".mp3", L".m4a", L".aac", L".flac", L".wav", L".wma", L".ogg", L".opus"};
    const wchar_t *dot = wcsrchr(f, L'.');
    for (int i = 0; dot && i < (int)(sizeof ext / sizeof ext[0]); i++)
        if (!_wcsicmp(dot, ext[i])) return 1;
    return 0;
}

static void song_path(wchar_t *out, size_t n, uint32_t id, const wchar_t *ext)
{
    swprintf(out, n, L"%ls\\%04x\\%08x.%ls", s_dst, id >> 16, id, ext);
}

static int by_name(const void *a, const void *b)
{
    return CompareStringEx(LOCALE_NAME_INVARIANT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS,
                           ((const Song *)a)->rel, -1, ((const Song *)b)->rel, -1, NULL, NULL, 0) - CSTR_EQUAL;
}

static int by_id(const void *a, const void *b)
{
    const uint32_t x = ((const Song *)a)->id, y = ((const Song *)b)->id;
    return (x > y) - (x < y);
}

static int track_by_id(const void *a, const void *b)
{
    const uint32_t x = ((const Track *)a)->id, y = ((const Track *)b)->id;
    return (x > y) - (x < y);
}

/* 31 characters. The game's font has no letters with accents (it draws a box): the plain letter instead. */
static void short_name(wchar_t out[32], const wchar_t *in, size_t len)
{
    wchar_t wide[MAX_PATH * 4];
    int n = len ? FoldStringW(MAP_COMPOSITE, in, (int)len, wide, MAX_PATH * 4) : 0, o = 0;
    memset(out, 0, 64);
    for (int i = 0; i < n && o < 31; i++) {
        wchar_t c = wide[i];
        if (c >= 0x300 && c < 0x370) continue;      /* the accent, split off by MAP_COMPOSITE */
        if (c == 0x2018 || c == 0x2019) c = '\'';
        else if (c == 0x201C || c == 0x201D) c = '"';
        else if (c == 0x2013 || c == 0x2014) c = '-';
        out[o++] = c;
    }
}

static void add_track(const wchar_t *folder, const wchar_t *name)
{
    wchar_t pat[MAX_PATH * 2];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    Track *t = &s_tracks[s_ntracks];
    uint32_t next = 0;

    if (s_ntracks == MAX_TRACKS) {
        fprintf(stderr, "[MUSIC] more than %d folders: the rest is left out\n", MAX_TRACKS);
        return;
    }
    memset(t, 0, sizeof *t);
    swprintf(pat, MAX_PATH * 2, L"%ls\\%ls*", s_src, folder);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        Song *s;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !is_song(fd.cFileName)) continue;
        if (wcslen(folder) + wcslen(fd.cFileName) >= MAX_PATH) continue;
        if (t->count == MAX_SONGS) {
            fprintf(stderr, "[MUSIC] %ls: more than %d songs, the rest is left out\n", name, MAX_SONGS);
            break;
        }
        t->songs = realloc(t->songs, (t->count + 1) * sizeof(Song));
        s = &t->songs[t->count++];
        memset(s, 0, sizeof *s);
        swprintf(s->rel, MAX_PATH, L"%ls%ls", folder, fd.cFileName);
        short_name(s->name, fd.cFileName, wcsrchr(fd.cFileName, L'.') - fd.cFileName);
        s->size = (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        s->time = (uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32 | fd.ftLastWriteTime.dwLowDateTime;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (!t->count) return;
    qsort(t->songs, t->count, sizeof(Song), by_name);
    wcscpy_s(t->name, MAX_PATH, name);

    /* the ids of the last import */
    for (int i = 0; i < t->count; i++)
        for (int k = 0; k < s_nold; k++)
            if (!_wcsicmp(s_old[k].rel, t->songs[i].rel)) {
                Song *s = &t->songs[i];
                wchar_t wma[MAX_PATH * 2];
                s->id = s_old[k].id;
                t->id = s->id >> 16;
                song_path(wma, MAX_PATH * 2, s->id, L"WMA");
                if (s_old[k].size == s->size && s_old[k].time == s->time && s_old[k].ms) {
                    if (s_old[k].ms == BAD) s->convert = -1;    /* not tried again until the file changes */
                    else if (GetFileAttributesW(wma) != INVALID_FILE_ATTRIBUTES) s->ms = s_old[k].ms;
                }
                break;
            }
    if (!t->id) t->id = s_next_track++;
    for (int k = 0; k < s_nold; k++)        /* ids of songs taken away aren't given out again */
        if (s_old[k].id >> 16 == t->id && (s_old[k].id & 0xFFFF) >= next) next = (s_old[k].id & 0xFFFF) + 1;
    for (int i = 0; i < t->count; i++) {
        if (!t->songs[i].id) t->songs[i].id = t->id << 16 | next++;
        if (!t->songs[i].convert) t->songs[i].convert = !t->songs[i].ms;
    }
    qsort(t->songs, t->count, sizeof(Song), by_id);
    s_ntracks++;
}

static void find_songs(void)
{
    wchar_t pat[MAX_PATH * 2];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    swprintf(pat, MAX_PATH * 2, L"%ls\\*", s_src);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') {
            wchar_t sub[MAX_PATH + 2];
            swprintf(sub, MAX_PATH + 2, L"%ls\\", fd.cFileName);
            add_track(sub, fd.cFileName);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    add_track(L"", L"My Music");
    qsort(s_tracks, s_ntracks, sizeof(Track), track_by_id);
}

/* ── converting: Windows' own decoders and WMA encoder ── */

static void audio_type(IMFMediaType *t, const GUID *sub, UINT32 rate)
{
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, sub);
    if (!rate) return;
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * 4);
    IMFMediaType_SetUINT32(t, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
}

/* The encoder's 44.1 kHz stereo type nearest 128 kbit/s: WAVE format 0x161, the one the game's decoder knows */
static IMFMediaType *wma_type(void)
{
    IMFCollection *all = NULL;
    IMFMediaType *best = NULL;
    DWORD n = 0;
    int off = 1 << 30;
    if (FAILED(MFTranscodeGetAudioOutputAvailableTypes(&MFAudioFormat_WMAudioV8, MFT_ENUM_FLAG_ALL, NULL, &all)))
        return NULL;
    IMFCollection_GetElementCount(all, &n);
    for (DWORD i = 0; i < n; i++) {
        IUnknown *u = NULL;
        IMFMediaType *t = NULL;
        UINT32 rate = 0, ch = 0, bytes = 0;
        if (FAILED(IMFCollection_GetElement(all, i, &u))) continue;
        if (SUCCEEDED(IUnknown_QueryInterface(u, &IID_IMFMediaType, (void **)&t))) {
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bytes);
            if (rate == 44100 && ch == 2 && abs((int)bytes * 8 - 128000) < off) {
                off = abs((int)bytes * 8 - 128000);
                if (best) IMFMediaType_Release(best);
                best = t;
                IMFMediaType_AddRef(best);
            }
            IMFMediaType_Release(t);
        }
        IUnknown_Release(u);
    }
    IMFCollection_Release(all);
    return best;
}

#define TRY(x) do { hr = (x); if (FAILED(hr)) { step = #x; goto done; } } while (0)

static void convert(Song *s)
{
    wchar_t in[MAX_PATH * 2], tmp[MAX_PATH * 2], out[MAX_PATH * 2];
    IMFSourceReader *rd = NULL;
    IMFSinkWriter *wr = NULL;
    IMFMediaType *pcm = NULL, *wma = NULL;
    IMFAttributes *at = NULL;
    DWORD stream = 0;
    LONGLONG bytes = 0;
    const char *step = "";
    HRESULT hr;

    swprintf(in, MAX_PATH * 2, L"%ls\\%ls", s_src, s->rel);
    song_path(tmp, MAX_PATH * 2, s->id, L"tmp");
    song_path(out, MAX_PATH * 2, s->id, L"WMA");
    *wcsrchr(out, L'\\') = 0;
    CreateDirectoryW(out, NULL);
    song_path(out, MAX_PATH * 2, s->id, L"WMA");

    TRY(MFCreateSourceReaderFromURL(in, NULL, &rd));
    TRY(IMFSourceReader_SetStreamSelection(rd, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE));
    TRY(IMFSourceReader_SetStreamSelection(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE));
    TRY(MFCreateMediaType(&pcm));
    audio_type(pcm, &MFAudioFormat_PCM, 44100);     /* the reader resamples and mixes down */
    TRY(IMFSourceReader_SetCurrentMediaType(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, pcm));

    wma = wma_type();
    if (!wma) { hr = MF_E_TOPO_CODEC_NOT_FOUND; step = "Windows has no WMA encoder"; goto done; }
    TRY(MFCreateAttributes(&at, 2));
    IMFAttributes_SetGUID(at, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_ASF);
    IMFAttributes_SetUINT32(at, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    TRY(MFCreateSinkWriterFromURL(tmp, NULL, at, &wr));
    TRY(IMFSinkWriter_AddStream(wr, wma, &stream));
    TRY(IMFSinkWriter_SetInputMediaType(wr, stream, pcm, NULL));
    TRY(IMFSinkWriter_BeginWriting(wr));
    while (!s_cancel) {
        DWORD flags = 0;
        IMFSample *smp = NULL;
        TRY(IMFSourceReader_ReadSample(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &smp));
        if (smp) {
            DWORD n = 0;
            /* times counted from the samples: a file's own may start late or jump */
            IMFSample_GetTotalLength(smp, &n);
            IMFSample_SetSampleTime(smp, bytes * 10000000 / 176400);
            IMFSample_SetSampleDuration(smp, (LONGLONG)n * 10000000 / 176400);
            bytes += n;
            hr = IMFSinkWriter_WriteSample(wr, stream, smp);
            IMFSample_Release(smp);
            if (FAILED(hr)) { step = "WriteSample"; goto done; }
        }
        if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) break;
    }
    if (s_cancel) { hr = E_ABORT; goto done; }
    if (bytes < 176400) { hr = E_FAIL; step = "less than a second of sound"; goto done; }
    TRY(IMFSinkWriter_Finalize(wr));
done:
    if (wr) IMFSinkWriter_Release(wr);
    if (rd) IMFSourceReader_Release(rd);
    if (pcm) IMFMediaType_Release(pcm);
    if (wma) IMFMediaType_Release(wma);
    if (at) IMFAttributes_Release(at);
    if (SUCCEEDED(hr) && !MoveFileExW(tmp, out, MOVEFILE_REPLACE_EXISTING)) {
        hr = HRESULT_FROM_WIN32(GetLastError());
        step = "MoveFile";
    }
    if (FAILED(hr)) {
        DeleteFileW(tmp);
        if (hr == E_ABORT) return;
        s->convert = -1;
        fprintf(stderr, "[MUSIC] cannot use %ls: 0x%08lX (%s)\n", s->rel, hr, step);
        return;
    }
    s->ms = (uint32_t)(bytes * 1000 / 176400);
    s->convert = 0;
}

static DWORD WINAPI worker(LPVOID unused)
{
    LONG i;
    (void)unused;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    while (!s_cancel && (i = InterlockedIncrement(&s_next) - 1) < s_njobs) {
        convert(s_jobs[i]);
        InterlockedIncrement(&s_done);
    }
    CoUninitialize();
    return 0;
}

static LRESULT CALLBACK wnd_proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_CLOSE) { s_cancel = 1; return 0; }      /* start now; the rest is converted next time */
    if (m == WM_CTLCOLORSTATIC) return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    return DefWindowProcW(w, m, a, b);
}

static void convert_all(int show)
{
    HANDLE th[8];
    HWND w = NULL, text = NULL;
    SYSTEM_INFO si;
    int n;
    LONG shown = -1;

    GetSystemInfo(&si);
    n = (int)si.dwNumberOfProcessors;
    if (n > 8) n = 8;
    if (n > s_njobs) n = s_njobs;
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        fprintf(stderr, "[MUSIC] Windows Media Foundation is missing: no music is imported\n");
        return;
    }
    if (show) {
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"mlb2k5music";
        wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        RegisterClassW(&wc);
        w = CreateWindowW(wc.lpszClassName, L"The Ninth Inning", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                          (GetSystemMetrics(SM_CXSCREEN) - 440) / 2, (GetSystemMetrics(SM_CYSCREEN) - 140) / 2,
                          440, 140, NULL, NULL, wc.hInstance, NULL);
        text = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTER, 10, 25, 405, 60, w, NULL, wc.hInstance, NULL);
        SendMessageW(text, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 0);
    }
    for (int i = 0; i < n; i++) th[i] = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    for (;;) {
        MSG m;
        DWORD r = MsgWaitForMultipleObjects(n, th, TRUE, 200, QS_ALLINPUT);
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (text && s_done != shown) {
            wchar_t t[160];
            shown = s_done;
            swprintf(t, 160, L"Getting your music ready: %ld of %d songs.\n\nThis happens once for new songs. "
                     L"Close this window to play now.", shown, s_njobs);
            SetWindowTextW(text, t);
        }
        if (r < WAIT_OBJECT_0 + (DWORD)n && r != WAIT_TIMEOUT) {
            if (WaitForMultipleObjects(n, th, TRUE, 0) != WAIT_TIMEOUT) break;
        }
        if (WaitForMultipleObjects(n, th, TRUE, 0) == WAIT_OBJECT_0) break;
    }
    for (int i = 0; i < n; i++) CloseHandle(th[i]);
    if (w) DestroyWindow(w);
    MFShutdown();
}

/* ── the database ── */

static int write_file(const wchar_t *name, const void *data, size_t len)
{
    wchar_t tmp[MAX_PATH * 2], out[MAX_PATH * 2];
    FILE *f;
    int ok;
    swprintf(tmp, MAX_PATH * 2, L"%ls\\%ls.tmp", s_dst, name);
    swprintf(out, MAX_PATH * 2, L"%ls\\%ls", s_dst, name);
    f = _wfopen(tmp, L"wb");
    if (!f) return 0;
    ok = fwrite(data, 1, len, f) == len;
    ok = !fclose(f) && ok;
    return ok && MoveFileExW(tmp, out, MOVEFILE_REPLACE_EXISTING);
}

static int write_database(int *songs_out)
{
    int groups = 0, nt = 0, total = 0, g = 0, ok;
    uint32_t *db;
    for (int i = 0; i < s_ntracks; i++) groups += (s_tracks[i].count + 5) / 6;
    db = calloc(101 + groups, 512);
    if (!db) return 0;
    for (int i = 0; i < s_ntracks; i++) {
        const Track *t = &s_tracks[i];
        uint32_t *d = db + 128 * (1 + nt), n = 0, ms = 0;
        for (int k = 0; k < t->count; k++) {
            const Song *s = &t->songs[k];
            uint32_t *q;
            if (!s->ms || s->convert) continue;
            q = db + 128 * (101 + g + n / 6);
            if (n % 6 == 0) {
                q[0] = 0x31073; q[1] = t->id; q[2] = n / 6;
                d[3 + n / 6] = g + n / 6;
            }
            q[4 + n % 6] = s->id;
            q[10 + n % 6] = s->ms;
            memcpy(q + 16 + 16 * (n % 6), s->name, 64);
            n++;
            ms += s->ms;
        }
        if (!n) continue;
        d[0] = 0x21371; d[1] = t->id; d[2] = n; d[87] = ms;
        short_name((wchar_t *)(d + 88), t->name, wcslen(t->name));
        db[3 + nt++] = t->id;
        g += (n + 5) / 6;
        total += n;
    }
    db[0] = 1; db[1] = nt; db[2] = s_next_track;
    ok = write_file(L"ST.DB", db, (size_t)(101 + g) * 512);
    free(db);
    *songs_out = total;
    return ok;
}

/* import.txt, UTF-16: `next soundtrack id`, then `id ms size time path` a line */
static void read_index(void)
{
    wchar_t path[MAX_PATH * 2], line[MAX_PATH + 100];
    FILE *f;
    swprintf(path, MAX_PATH * 2, L"%ls\\import.txt", s_dst);
    f = _wfopen(path, L"rt, ccs=UTF-16LE");
    if (!f) return;
    if (fgetws(line, MAX_PATH + 100, f)) swscanf(line, L"%u", &s_next_track);
    while (fgetws(line, MAX_PATH + 100, f)) {
        Old o;
        int at = 0;
        memset(&o, 0, sizeof o);
        line[wcscspn(line, L"\r\n")] = 0;
        if (swscanf(line, L"%x %u %llu %llu %n", &o.id, &o.ms, &o.size, &o.time, &at) < 4 || !at) continue;
        wcscpy_s(o.rel, MAX_PATH, line + at);
        s_old = realloc(s_old, (s_nold + 1) * sizeof(Old));
        s_old[s_nold++] = o;
    }
    fclose(f);
}

static int write_index(void)
{
    size_t cap = 64, n = 0;
    wchar_t *b;
    int ok;
    for (int i = 0; i < s_ntracks; i++) cap += s_tracks[i].count * (size_t)(MAX_PATH + 80);
    b = malloc(cap * sizeof *b);
    if (!b) return 0;
    n += swprintf(b + n, cap - n, L"\xFEFF%u\r\n", s_next_track);
    for (int i = 0; i < s_ntracks; i++)
        for (int k = 0; k < s_tracks[i].count; k++) {
            const Song *s = &s_tracks[i].songs[k];
            n += swprintf(b + n, cap - n, L"%08x %u %llu %llu %ls\r\n", s->id, s->convert < 0 ? BAD : s->convert ? 0 : s->ms,
                          s->size, s->time, s->rel);
        }
    ok = write_file(L"import.txt", b, n * sizeof *b);
    free(b);
    return ok;
}

static void remove_gone(void)
{
    for (int k = 0; k < s_nold; k++) {
        wchar_t p[MAX_PATH * 2];
        int used = 0;
        for (int i = 0; i < s_ntracks && !used; i++)
            for (int j = 0; j < s_tracks[i].count && !used; j++)
                used = s_tracks[i].songs[j].id == s_old[k].id;
        if (used) continue;
        song_path(p, MAX_PATH * 2, s_old[k].id, L"WMA");
        DeleteFileW(p);
        *wcsrchr(p, L'\\') = 0;
        RemoveDirectoryW(p);        /* only when empty */
    }
}

void music_import(const char *music_dir, const char *save_dir, int show)
{
    static const wchar_t *const part[] = {L"TDATA", L"fffe0000", L"music"};
    wchar_t db[MAX_PATH * 2], ix[MAX_PATH * 2];
    int songs = 0, failed = 0, ok;

    if (!MultiByteToWideChar(CP_ACP, 0, music_dir, -1, s_src, MAX_PATH) ||
        !MultiByteToWideChar(CP_ACP, 0, save_dir, -1, s_dst, MAX_PATH - 64)) return;
    CreateDirectoryW(s_src, NULL);
    for (int i = 0; i < 3; i++) {
        wcscat_s(s_dst, MAX_PATH, L"\\");
        wcscat_s(s_dst, MAX_PATH, part[i]);
        CreateDirectoryW(s_dst, NULL);
    }
    swprintf(db, MAX_PATH * 2, L"%ls\\ST.DB", s_dst);
    swprintf(ix, MAX_PATH * 2, L"%ls\\import.txt", s_dst);
    if (GetFileAttributesW(db) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(ix) == INVALID_FILE_ATTRIBUTES) {
        printf("[MUSIC] ST.DB was not made here (a console's?): used as it is\n");
        return;
    }
    read_index();
    find_songs();
    for (int i = 0; i < s_ntracks; i++)
        for (int k = 0; k < s_tracks[i].count; k++)
            if (s_tracks[i].songs[k].convert == 1) {
                s_jobs = realloc(s_jobs, (s_njobs + 1) * sizeof *s_jobs);
                s_jobs[s_njobs++] = &s_tracks[i].songs[k];
            }
    if (s_njobs) convert_all(show);
    for (int i = 0; i < s_njobs; i++) failed += s_jobs[i]->convert != 0;
    ok = write_index() && write_database(&songs);       /* the index first: a ST.DB alone counts as a console's */
    if (ok) remove_gone();
    printf("[MUSIC] %ls: %d songs in %d folders, %d new, %d not converted%s\n", s_src, songs, s_ntracks,
           s_njobs - failed, failed, ok ? "" : "; the database could NOT be written");
    for (int i = 0; i < s_ntracks; i++) free(s_tracks[i].songs);
    free(s_jobs);
    free(s_old);
}
