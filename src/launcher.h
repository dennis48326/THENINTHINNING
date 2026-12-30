/* The start-up launcher (launcher.cpp): opens in the game window before
 * anything loads, picks the game files, the music folder and the PC options,
 * and keeps them in TheNinthInning.ini beside the exe. Escape in the game comes back
 * to it (main.c leave_game: the exe starts again with --launcher; the
 * recompiled runtime sits at fixed addresses and cannot be set up twice in one
 * process). */
#ifndef MLB_LAUNCHER_H
#define MLB_LAUNCHER_H

#ifdef __cplusplus
extern "C" {
#endif


enum { MLB_ASPECT_4_3, MLB_ASPECT_16_9, MLB_ASPECT_STRETCH };

/* Paths are in the ANSI code page, as main.c and the toolkit use them. */
typedef struct {
    char game_dir[1024];     /* game=       "" = found beside the exe (mlb_game_dir) */
    char save_dir[1024];     /* saves=      "" = `saves` beside the game files */
    char music_dir[1024];    /* music=      "" = `music` beside the game files */
    int  fullscreen;         /* fullscreen= the display's own size, borderless */
    int  window_w, window_h; /* window=     WxH, windowed mode */
    int  aspect;             /* aspect=     4:3 | 16:9 (the game's widescreen mode) | stretch */
    int  msaa;               /* msaa=       1 (off), 2, 4, 8 */
    int  aniso;              /* aniso=      1 (the game's own), 2, 4, 8, 16 */
    int  scale;              /* resolution= auto (0) or 1..8 x the game's 640x480 / 720x480 */
    int  audio;              /* audio=      0 = muted */
    int  show_launcher;      /* launcher=   0 = straight into the game */
} MlbSettings;

void mlb_settings_load(MlbSettings *s);         /* defaults, then TheNinthInning.ini */
void mlb_settings_save(const MlbSettings *s);
/* The folders the settings mean (environment, setting, default). */
void mlb_game_dir(const MlbSettings *s, char *out, int size);
void mlb_save_dir(const MlbSettings *s, char *out, int size);
void mlb_music_dir(const MlbSettings *s, char *out, int size);

/* Runs the launcher in the game window (gfx_open done) until PLAY BALL (1;
 * settings saved) or QUIT / the window closing (0; settings saved).
 * Tests: MLB_LAUNCHER_TEST=<seconds>[:<page 0-4>][:quit]: that page, PLAY BALL
 * (or QUIT) by itself after that time; MLB_LAUNCHER_SHOT=<file.bmp>: its last
 * frame; MLB_LAUNCHER_MOUSE="<ms>:<move|down|up>:<x>:<y>,<ms>:shot:<file.bmp>":
 * a scripted mouse (client pixels); MLB_LAUNCHER_IMAGE=<iso>: as if dropped on the window. */
int mlb_launcher_run(MlbSettings *s);

#ifdef __cplusplus
}
#endif
#endif
