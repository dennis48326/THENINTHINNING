# The Ninth Inning

Major League Baseball 2K5: World Series Edition as a native Windows program. The original Xbox game (`default.xbe`), statically
recompiled to C with [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) and built as an x64 Windows program. Graphics: Direct3D 11.
Controllers and window: SDL3. The game's data is read from the unpacked disc in `../game_files`; none of it is in the exe.
Started 2026-12-29 from the NHL 2K5 port.

Made by a fan, not by or for the game's makers. This repository holds no game files and no code made from them: you need your own copy
of the game (the North American Xbox release of the World Series Edition).

## Playing

`build/RelWithDebInfo/TheNinthInning.exe` opens the launcher: game files (a folder or a disc image to unpack), display, graphics,
music folder, controls. PLAY BALL (or Enter, or Start on a pad) starts the game; `--no-launcher` skips the launcher.

F11: full screen. Escape: back to the launcher; what the game hasn't saved is lost. Saves are in `../saves`.
A log, `TheNinthInning.log`, is written beside the exe.

Controllers: any pad SDL knows, up to four. A/B/X/Y by position; the shoulders are White (left) and Black (right).
The keyboard map is on the launcher's CONTROLS page.

Your own songs: `../music` (a folder in it = an album), for the game's Stadium Soundtracks and Player Soundtracks.

The game's XBOX LIVE menu has nothing to connect to: online play is not ported.

## Setting up

The C code of the game itself (`src/recomp/gen`) is generated on your machine from its `default.xbe` and is never committed.

You need Windows, Visual Studio with the C++ desktop tools, CMake 3.20 or later, Python 3.10 or later with
`pip install capstone`, SDL3's Visual C++ development package (3.4.10 used here) and the Dear ImGui sources (1.91.9b).

1. In an empty folder, get the parts side by side:

       git clone https://github.com/dennis48326/THENINTHINNING.git mlb2k5
       git clone https://github.com/sp00nznet/xboxrecomp.git
       git -C xboxrecomp checkout e71693bb389e604cefd2f39dc35cc18b1a8ff5c2
       git -C xboxrecomp apply ../mlb2k5/toolkit/xboxrecomp.patch
       cp -r mlb2k5/analysis analysis

   (`analysis` there is the working copy; copy changes back into this one to commit them.)

2. Unpack your own disc image: in `xboxrecomp`, `py -3 -m tools.xiso unpack <disc image>.iso -o ../game_files`

3. From Git Bash in the folder above this one:

       analysis/regen.sh    # xbe -> src/recomp/gen; after changing seeds or adding a sub_X to d3d_hle.c
       cd mlb2k5; cmake -S . -B build -DMLB_SDL3_DIR=<SDL3 folder>/cmake -DMLB_IMGUI_DIR=<Dear ImGui folder>; cd ..
       analysis/build.sh    # 8 min in full

`src/recomp/gen` holds the game's own code: never commit it, or any game file.

## How it was made

The executable is a near twin of NHL 2K5's: the same libraries and much of the same engine at other addresses.
- `analysis/twin.py <nhl va>`: the same function here, by its code with the addresses masked (needs NHL 2K5's files too).
- `analysis/seed_functions.json`: functions the disassembler misses (`add_seeds.py` adds one).
- `src` was made from NHL 2K5's by `analysis/make_port.py` and then changed by hand: don't run that again.
- The toolkit is xboxrecomp with changes, `toolkit/xboxrecomp.patch`: the NHL port's and two more (below).
- Inside, the project is `mlb2k5` (folder, CMake target, `MLB_` switches).
- `src/d3d_hle.c`: the 17 Direct3D entry points the game calls, and its idle thread (0x344A0), which spun on a lock.
- Frame rate: 60. The game itself asks for 30 in some scenes (intros, replays), through a stack of rates (push 0x280FC0,
  pop 0x281030; the time step is 0x7FD2AC, vblanks a frame 0x49A5B4). Left as it is.
- Left out of NHL 2K5's: online play, the sync test, the roster fixes, 60 fps scenes.

### The light on the players

What this game does and the other 2K5 games don't; without it the uniforms are flat white.

1. It draws the players' light into a buffer beside the picture (0x814ECE80, 720x480), with the picture's own depth buffer.
2. It draws their shadow volumes into that depth buffer's stencil.
3. It draws the players again, reading the light buffer as one texture and *the depth buffer itself* as another. The low byte
   of a depth word is the stencil, so its blue says "in shadow", and the combiners choose by it.

This needed two things:
- `src/depth_share.inc`: depth buffers are shared by address, whatever colour buffer they are used with, and can be read as textures.
- In the toolkit (`nv2a_pb_exec.c`): SET_TEXTURE_IMAGE_RECT is a register of its own. The game sends the 720x480 once; before, any
  ordinary texture on the same stage overwrote it, and the light buffer was read at the wrong size.

### The screens past number 255

The game makes every screen with one switch of 991 cases (0x1186F0). The toolkit read at most 256 entries of a jump table; the rest did
nothing (XBOX LIVE: a black picture for good). The limit in `tools/recomp/lifter.py` is 4096 now. NHL 2K5 has a table that is cut the
same way (0x153AA4).

## When something doesn't happen in the game

Look for `resolve VA` in the log first: a function reached only through a pointer can be missed, and then its call does nothing.
`analysis/add_seeds.py <va>=<note>`, regen, build.

- `analysis/tomatch.sh random:7`: start, play into an exhibition game, press random buttons. `analysis/play.sh do|alive|stop`
- `analysis/see.sh <name>`: a picture into `analysis/shots`; `sh.py <name>..`: several in one
- `analysis/play.sh do "pick:<x>,<y>:<file.bmp>"`: every draw of the next frame over that pixel (in 720x480), with its textures,
  combiners and vertices, into the log; and the picture. This is how the light was found.
- `analysis/xfn.py <va>`, `xref.py <va>`, `xda.py <va>`, `callers.py <va>`, `scan_gaps.py`, `seed_sweep.py`
- `MLB_FRAME_LOG=1` + `benchsum.py`, `MLB_LAUNCHER_TEST`, `MLB_ESCAPE_AT`, `RECOMP_AUDIO_WAV=<file>`
