"""One-time: mlb2k5/src from the NHL 2K5 port's program (Q:/Claude/2KHOCKEY/nhl2k5, read only). --force overwrites."""
import os, re, struct, sys
N = 'Q:/Claude/2KHOCKEY/nhl2k5/'; D = 'Q:/Claude/THENINTHINNING/mlb2k5/'
X = open('Q:/Claude/THENINTHINNING/game_files/default.xbe', 'rb').read()
NL = chr(10)


def rd(n): return open(N + n, encoding='utf-8', newline='').read().replace('\r\n', NL)
def put(n, t):
    if os.path.exists(D + n) and '--force' not in sys.argv:
        print('kept', n); return
    with open(D + n + '.tmp', 'w', encoding='utf-8', newline=NL) as f: f.write(t)
    os.replace(D + n + '.tmp', D + n); print('wrote', n, len(t))
def ren(t):
    t = (t.replace('NHL_', 'MLB_').replace('nhl_', 'mlb_').replace('NhlSettings', 'MlbSettings')
          .replace('"ESPN NHL 2K5"', '"The Ninth Inning"'))
    for e in ('.ini', '.log', '.exe', '_shaders.bin'): t = t.replace('nhl2k5' + e, 'TheNinthInning' + e)
    return t.replace('nhl2k5', 'mlb2k5').replace('ESPN NHL 2K5', 'Major League Baseball 2K5').replace('NHL 2K5', 'MLB 2K5')
def sub1(t, a, b):
    assert t.count(a) == 1, (t.count(a), a[:80]); return t.replace(a, b)
def cut(t, a, b, new=''):
    assert t.count(a) == 1, (t.count(a), a[:80])
    i = t.index(a); j = t.index(b, i); return t[:i] + new + t[j:]
def drop_line(t, part):
    k = [l for l in t.split(NL) if part in l]
    assert len(k) == 1, (len(k), part); return t.replace(k[0] + NL, '')


for n in ('gfx_d3d11.h', 'gfx_d3d11.c', 'gpu_time.inc', 'ps_compare.inc', 'ps_spec.inc', 'input_sdl.c', 'prof.c',
          'recomp_manual.c', 'disc_image.inc'):
    put('src/' + n, ren(rd('src/' + n)))
put('src/music_import.c', ren(rd('src/music_import.c')).replace('0x27662C, 0x2766E3, 0x27690B', "NHL 2K5's 0x27662C, 0x2766E3, 0x27690B"))

# ---- Direct3D: the same 17 entry points, at this game's addresses (analysis/d3d_calls.py)
MAP = {'0039EE20': '00375840', '0039EE40': '00375860', '0039EEF0': '00375910', '0039EF80': '003759A0', '0039F0D0': '00375AF0',
       '0039F120': '00375B40', '0039F130': '00375B50', '0039F150': '00375B70', '0039F180': '00375BA0', '0039F1D0': '00375BF0',
       '0039F980': '003763A0', '003A0AA0': '00377540', '003A0C50': '003776F0', '003A10D0': '00377B70', '003A16D0': '00378170',
       '003A16F0': '00378190', '003A1CD0': '00378770', '003CEA10': '003A5430', '003CEA1B': '003A543B'}
h = rd('src/d3d_hle.c')
h = h[:h.index('/* The sync test (sync_test.inc)')]
idle = h[h.index('/* 0x344E0: the loop of the thread'):]
h = h[:h.index('/* The game\'s frame rate (0x2B09F0')]
j = h.rindex('/* \u2500\u2500 The idle-time thread')
h = h[:j]
for a, b in MAP.items():
    h = sub1(h, 'void sub_%s(void)' % a, 'void sub_%s(void)' % b)
h = sub1(h, 'static void roster_fuzz_frame(void);        /* roster_fuzz.inc */' + NL, '')
h = sub1(h, '    roster_fuzz_frame();' + NL, '')
h = sub1(h, 'v < 0x431E00', 'v < 0x408AA0')
h = h.replace('(NFL 2K5 never calls it; this game does, at 0x247550.)', '(Called at 0x217E00.)')
h = '''/*
 * Major League Baseball 2K5 (The Ninth Inning) -- the game's Direct3D, replaced at its boundary.
 *
 * The game statically links XDK 5849's D3D8 (section D3D, 0x375840-0x38710C)
 * but calls only 17 of its entry points, nearly all from one small module at
 * 0x1BBA0-0x1C0A0 (analysis/d3d_calls.py, analysis/xbsymbols.txt). It is the
 * module ESPN NHL 2K5 has at 0x1BB30: this file started as that port's, which
 * started as the NFL 2K5 port's. The game draws by writing NV2A commands
 * itself, in its own command buffer.
 * Comments below with other addresses than those are NFL 2K5's.
 *
''' + h[h.index(' * So the replacements here own'):]
for a, b in {'344E0': '344A0', '34540': '34500', '34550': '34510', '34440': '34400', '0x431E54': '0x408AF4', '0x431E50': '0x408AF0',
             '55BC44': '5FAB14', '55BC48': '5FAB18', '55BE08': '5FACD8', '55BDEC': '5FACBC'}.items():
    if a == '34440':            # (0x34480 -> 0x34440 and 0x34440 -> 0x34400: in that order)
        idle = idle.replace('34440', '@@').replace('34480', '34440').replace('@@', '34400')
    else:
        idle = idle.replace(a, b)
h += '/* \u2500\u2500 The idle-time thread \u2500\u2500 */' + NL * 2 + idle
put('src/d3d_hle.c', ren(h))

# ---- start-up
m = ren(rd('src/main.c'))
entry = struct.unpack_from('<I', X, 0x128)[0] ^ 0xA8FC57AB
m = re.sub(r'#define YOUR_GAME_ENTRY_POINT +0x[0-9A-F]+', '#define YOUR_GAME_ENTRY_POINT   0x%08X' % entry, m)
m = drop_line(m, 'set_option("MLB_NET_NAME"')
m = drop_line(m, 'set_option("MLB_LIVE"')
m = cut(m, '/* The game goes to the console', '/* Escape, and the window')
m = sub1(m, 'static int s_leave_online;' + NL, '')
m = sub1(m, '--launcher%s", exe, s_leave_online ? L" --online" : L"");', '--launcher", exe);')
m = m.replace('"ESPN MLB 2K5 - finishing', '"The Ninth Inning - finishing').replace('"Major League Baseball 2K5 - finishing', '"The Ninth Inning - finishing')
m = m.replace('=== Major League Baseball 2K5 - Static', '=== The Ninth Inning (Major League Baseball 2K5) - Static')
m = sub1(m, ' * Major League Baseball 2K5 (Xbox) -- the Windows', ' * The Ninth Inning: Major League Baseball 2K5 (Xbox) -- the Windows')
put('src/main.c', m)

# ---- launcher: no ONLINE page; a ball field instead of the rink
l = rd('src/launcher.cpp')
l = sub1(l, '"ESPN NHL 2K5").c_str());', '"The Ninth Inning").c_str());')
l = sub1(l, 'c.title.find("NHL 2K5")', 'c.title.find("Baseball 2K5")')
i = l.index('  // "ESPN" on a red slab'); j = l.index('  // the game status pill', i)
head = l[i:j].replace('"ESPN"', '"THE NINTH"').replace('"NHL 2K5"', '"INNING"').replace('16 * g_s, y), kWhite', '4 * g_s, y), kWhite')
head = head.replace('40 * g_s + tsz.x', '26 * g_s + tsz.x').replace('"PC EDITION"', '"MLB 2K5 ON PC"').replace('espnSz', 'tagSz')
l = ren(l[:i] + head + l[j:])
l = sub1(l, '#include "live_discord.h"' + NL, '')
l = sub1(l, '#include "online_page.inc"' + NL, '')
l = sub1(l, ', ONLINE (online_page.inc). FACE OFF', '. PLAY BALL')
l = l.replace('FACE OFF', 'PLAY BALL').replace('face off:', 'play ball:')
l = sub1(l, 'PageControls, PageOnline, PageCount', 'PageControls, PageCount')
l = sub1(l, '"CONTROLS", "ONLINE"}', '"CONTROLS"}')
l = re.sub(r'"Keyboard and gamepads",\n\s*"Friends and leaderboards"\}', '"Keyboard and gamepads"}', l)
l = drop_line(l, 'case PageOnline: page_online(l)')
l = drop_line(l, 'l.page = PageOnline;')
l = drop_line(l, 'std::strcpy(s->online_server, MLB_SERVER)')
l = NL.join(q for q in l.split(NL) if 'online_server' not in q and 'discord_name' not in q)
l = l.replace('about 4.6 GB', 'about 3.3 GB').replace('an ESPN broadcast-style', 'a broadcast-style').replace('ESPN red, white type on charcoal, a rink below', 'red, white type on charcoal, a ball field below')
l = l.replace('the ice, its lines and the boards', 'the grass, the base lines and the stands').replace('Your own songs in the arena', 'Your own songs in the game').replace('Songs for the arena.', 'Songs for the game.')
l = re.sub(r'kXbeTime = 0x[0-9A-F]+u, kXbeEntry = 0x[0-9A-F]+u', 'kXbeTime = 0x%08Xu, kXbeEntry = 0x%08Xu' % (
    struct.unpack_from('<I', X, 0x114)[0], struct.unpack_from('<I', X, 0x128)[0]), l)
l = cut(l, 'const ImVec4 kIce = ', 'const ImVec4 kOk', '''const ImVec4 kGrass = Rgb(0x3c, 0x8a, 0x34);
const ImVec4 kGrassFar = Rgb(0x1e, 0x55, 0x22);
''')
l = l.replace('and the rink gliding by', 'and the ball field gliding by').replace('drawn over the ice', 'drawn over the grass')
l = l.replace('// arena lights', '// stadium lights')
i = l.index('  dl->AddRectFilledMultiColor(ImVec2(0, top), sz, U32(kIceFar)'); j = l.index('  // stadium lights sweeping')
l = l[:i] + '''  dl->AddRectFilledMultiColor(ImVec2(0, top), sz, U32(kGrassFar), U32(kGrassFar), U32(kGrass), U32(kGrass));
  const float period = 1800 * g_s, lean = 46 * g_s;
  const float off = std::fmod(float(t) * 26.0f * g_s, period);
  auto band = [&](float x, float w, ImU32 c) {
    dl->AddQuadFilled(ImVec2(x, top), ImVec2(x + w * 0.8f, top), ImVec2(x + w - lean, sz.y), ImVec2(x - lean, sz.y), c);
  };
  // the mower's stripes
  for (float x = off - period; x < sz.x + 200 * g_s; x += 150 * g_s) band(x, 75 * g_s, U32(Rgb(0xff, 0xff, 0xff, 0.07f)));
  // repeating: the diamond with its bases and mound, then a foul line and the warning track
  const ImU32 dirt = U32(Rgb(0xa8, 0x6a, 0x3c)), chalk = U32(Rgb(0xf6, 0xf4, 0xee, 0.92f)), grass = U32(Rgb(0x34, 0x7c, 0x2e));
  for (float x = off - period; x < sz.x + period * 0.5f; x += period) {
    const ImVec2 c(x + 560 * g_s, top + h * 0.50f);
    auto diamond = [&](float rx, float ry, ImU32 col) {
      dl->AddQuadFilled(ImVec2(c.x, c.y - ry), ImVec2(c.x + rx, c.y), ImVec2(c.x, c.y + ry), ImVec2(c.x - rx, c.y), col);
    };
    dl->AddEllipseFilled(c, ImVec2(330 * g_s, h * 0.46f), dirt, 0, 64);
    diamond(262 * g_s, h * 0.355f, grass);
    dl->AddQuad(ImVec2(c.x, c.y - h * 0.40f), ImVec2(c.x + 296 * g_s, c.y), ImVec2(c.x, c.y + h * 0.40f), ImVec2(c.x - 296 * g_s, c.y),
                U32(Rgb(0xf6, 0xf4, 0xee, 0.45f)), 2 * g_s);
    dl->AddEllipseFilled(c, ImVec2(34 * g_s, h * 0.075f), dirt, 0, 32);
    dl->AddRectFilled(ImVec2(c.x - 9 * g_s, c.y - 2 * g_s), ImVec2(c.x + 9 * g_s, c.y + 1 * g_s), chalk);
    for (const ImVec2 b : {ImVec2(0, -h * 0.40f), ImVec2(296 * g_s, 0), ImVec2(0, h * 0.40f), ImVec2(-296 * g_s, 0)}) {
      const float w = 13 * g_s, v = 5 * g_s;
      dl->AddQuadFilled(ImVec2(c.x + b.x, c.y + b.y - v), ImVec2(c.x + b.x + w, c.y + b.y), ImVec2(c.x + b.x, c.y + b.y + v),
                        ImVec2(c.x + b.x - w, c.y + b.y), chalk);
    }
    band(x + 1130 * g_s, 8 * g_s, chalk);
    band(x + 1420 * g_s, 120 * g_s, dirt);
  }
  dl->AddRectFilled(ImVec2(0, top - 4 * g_s), ImVec2(sz.x, top), U32(Rgb(0x10, 0x2a, 0x14)));
''' + l[j:]
put('src/launcher.cpp', l)
q = ren(rd('src/launcher.h')).replace('FACE OFF', 'PLAY BALL')
q = NL.join(k for k in q.split(NL) if 'online_server' not in k and 'discord_name' not in k and '#define MLB_SERVER' not in k)
put('src/launcher.h', q.replace('page 0-5', 'page 0-4'))

# ---- build file
c = ren(rd('CMakeLists.txt'))
c = cut(c, "# Xbox Live's place", 'add_executable')
c = drop_line(c, '${LIVE_SOURCES}')
c = c.replace(' ${LIVE_DIR}', '').replace(' ${LIVE_LIBRARIES}', '')
c = sub1(c, 'target_include_directories(', 'set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME TheNinthInning)' + NL + 'target_include_directories(')
put('CMakeLists.txt', c)
for n in ('.gitattributes', '.gitignore', 'LICENSE'): put(n, ren(rd(n)))
