/* screen.c - the iPhone's picture, two OpenGL ES 2 textures (brightness and colour), or the browser's, one, drawn over Qt's own drawing.
 *
 * It runs inside Qt's afterRendering signal, with Qt's context current, and leaves every setting as it was. The
 * functions are looked up in the library that the unit's Qt itself uses. None that takes a float is called: the
 * unit's libraries want those in other registers than this compiler puts them. From SensusAuto. */
#include "unit.h"

enum {
  TRIANGLE_STRIP = 5, UNSIGNED_BYTE = 0x1401, FLOAT = 0x1406, RGBA = 0x1908, BGRA = 0x80E1, NEAREST = 0x2600, LUMINANCE = 0x1909, LUMINANCE_ALPHA = 0x190A, TEXTURE_2D = 0x0DE1, LINEAR = 0x2601, CLAMP = 0x812F,
  MAG = 0x2800, MIN = 0x2801, WRAP_S = 0x2802, WRAP_T = 0x2803, BLEND = 0x0BE2, DEPTH = 0x0B71, SCISSOR = 0x0C11, CULL = 0x0B44,
  STENCIL = 0x0B90, VIEWPORT = 0x0BA2, PROGRAM = 0x8B8D, ARRAY_BUFFER = 0x8892, ARRAY_BINDING = 0x8894, TEXTURE0 = 0x84C0,
  ACTIVE = 0x84E0, TEX_BINDING = 0x8069, ATTRIB_ENABLED = 0x8622, FRAGMENT = 0x8B30, VERTEX = 0x8B31, COMPILED = 0x8B81, LINKED = 0x8B82,
  ALIGNMENT = 0x0CF5, SAMPLES = 0x80A9, RENDERER = 0x1F01, EXTENSIONS = 0x1F03
};

#define GL(X) \
  X(unsigned, CreateShader, (unsigned)) X(void, ShaderSource, (unsigned, int, const char *const *, const int *)) \
  X(void, CompileShader, (unsigned)) X(void, GetShaderiv, (unsigned, unsigned, int *)) X(void, GetShaderInfoLog, (unsigned, int, int *, char *)) \
  X(unsigned, CreateProgram, (void)) X(void, AttachShader, (unsigned, unsigned)) X(void, BindAttribLocation, (unsigned, unsigned, const char *)) \
  X(void, LinkProgram, (unsigned)) X(void, GetProgramiv, (unsigned, unsigned, int *)) X(void, UseProgram, (unsigned)) \
  X(int, GetUniformLocation, (unsigned, const char *)) X(void, Uniform1i, (int, int)) X(void, Uniform1fv, (int, int, const float *)) X(void, Uniform2fv, (int, int, const float *)) \
  X(void, GenTextures, (int, unsigned *)) X(void, BindTexture, (unsigned, unsigned)) X(void, ActiveTexture, (unsigned)) \
  X(void, TexParameteri, (unsigned, unsigned, int)) X(void, PixelStorei, (unsigned, int)) \
  X(void, TexImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *)) \
  X(void, TexSubImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *)) \
  X(void, Viewport, (int, int, int, int)) X(void, GetIntegerv, (unsigned, int *)) X(unsigned char, IsEnabled, (unsigned)) \
  X(void, Enable, (unsigned)) X(void, Disable, (unsigned)) X(void, BindBuffer, (unsigned, unsigned)) \
  X(void, GetVertexAttribiv, (unsigned, unsigned, int *)) X(void, EnableVertexAttribArray, (unsigned)) X(void, DisableVertexAttribArray, (unsigned)) \
  X(void, VertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void *)) X(void, DrawArrays, (unsigned, int, int)) \
  X(unsigned, GetError, (void)) X(const char *, GetString, (unsigned))
#define X(ret, name, args) static ret (*gl##name) args;
GL(X)
#undef X

static volatile int px, py, pw, ph, pweb;
static int state;                                      /* 0 not set up, 1 ready, -1 it cannot be done */
enum { WAYS = 3, ROUND = 20, ROUNDS = 18 };
static unsigned programs[2][WAYS], *program, web_program, texture[3 * WAYS + 1];      /* programs: + 1 = the colours are two planes; textures: brightness and colour, or both colours, for each way; the last is the browser's */
static int web_w, web_h, last_kind = -1;
static video_picture tex;                              /* what the textures are made for */
volatile unsigned screen_drawn;

/* OpenGL takes a picture over point by point, so four brightnesses, or two pairs of colour, are handed over as one point of a texture a
 * quarter as wide, and the shader takes them apart. Which way is the quickest depends on the unit's OpenGL: the first pictures take turns,
 * 20 at a time, and the quickest is kept. The time is until the window's buffers are changed. The first round does not count: much else
 * begins then. */
static const char *const way_name[WAYS] = { "a point each", "four in one, RGBA", "four in one, BGRA" };
typedef struct { u32 n, asking, handing, shown, slow, most; } times;      /* ms: to ask OpenGL how things stand, to hand the picture over, all until it is shown */
static times sum[WAYS], lately;
static int way, ways = 1, proven, drawn_way, timing, tried;      /* ways 1: only "a point each". The packed "four in one" ways measured ~62-65 ms a picture on the IHU 3.0 against ~30 ms, so the comparison over the first pictures drew only about half of them. proven: a bit for each that OpenGL has taken a picture in; drawn_way: that of the picture in the textures; tried: pictures so far, until ROUND * ROUNDS */
static u32 began, asked, handed;

static void add(times *s, u32 all)
{
  s->n++; s->asking += asked; s->handing += handed; s->shown += all;
  if (handed > 25) s->slow++;
  if (all > s->most) s->most = all;
}
static void say(const char *name, const times *s)
{
  u32 n = s->n ? s->n : 1;
  LOG("[screen] %s, %u pictures: %u us to ask, %u us to hand over, %u us in all until shown, %u ms at most; %u took over 25 ms to hand over",
      name, s->n, s->asking * 1000 / n, s->handing * 1000 / n, s->shown * 1000 / n, s->most, s->slow);
}

void screen_swapped(void)                              /* the window's buffers have been changed. On the thread that draws */
{
  if (!timing) return;
  timing = 0;
  u32 t = GetTickCount() - began;
  if (tried < ROUND * ROUNDS) {
    if (tried >= ROUND * ways && tried % ROUND && t < 200) add(&sum[way], t);      /* the first of a turn still waits for the way before; 200: something else held it up */
    if (++tried < ROUND * ROUNDS) { way = tried / ROUND % ways; return; }
    way = 0;
    for (int i = 0; i < ways; i++) {
      say(way_name[i], &sum[i]);
      if (sum[i].n && sum[way].n && sum[i].shown * 1000 / sum[i].n < sum[way].shown * 1000 / sum[way].n) way = i;
    }
    LOG("[screen] from now on: %s", way_name[way]);
    return;
  }
  add(&lately, t);
  if (lately.n == 300) { say(way_name[way], &lately); memset(&lately, 0, sizeof lately); }
}

int screen_start(void)
{
  HANDLE dll = LoadLibraryW(L"libGLESv2.dll");
  if (!dll) { LOGE("[screen] libGLESv2.dll cannot be loaded, error %u", GetLastError()); return 0; }
#define X(ret, name, args) if (!(gl##name = GetProcAddressW(dll, L"gl" L## #name))) { LOGE("[screen] no gl%s", #name); return 0; }
  GL(X)
#undef X
  return 1;
}

void screen_place(int x, int y, int w, int h, int web) { pw = 0; px = x; py = y; ph = h; pweb = web; pw = w; }

static const char vertex_text[] =                      /* t: v, where the rows are longer than the picture is wide */
  "attribute highp vec2 p; uniform highp float share; varying highp vec2 v, t;"
  "void main() { v = vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5); t = vec2(v.x * share, v.y); gl_Position = vec4(p, 0.0, 1.0); }";

/* PACKED: four points in one. The middle of a point of the window says exactly which of the four it is.
 * PLANAR: the colours are two planes. BT.601, 16 to 235 */
static const char fragment_text[] =
  "uniform sampler2D y; uniform sampler2D c; uniform sampler2D d; uniform highp vec2 size; varying highp vec2 v, t;\n"
  "#ifdef PACKED\n"
  "mediump float one(mediump vec4 four, highp float x) { return dot(four, vec4(equal(vec4(floor(x - 4.0 * floor(x * 0.25) + 0.5)), vec4(0.0, 1.0, 2.0, 3.0)))); }\n"
  "#endif\n"
  "void main() {\n"
  "#ifdef PACKED\n"
  "  highp float x = floor(v.x * size.x);\n"
  "  mediump float l = one(texture2D(y, t).ORDER, x);\n"
  "#ifdef PLANAR\n"
  "  highp float k = floor(x * 0.5); mediump vec2 e = vec2(one(texture2D(c, t).ORDER, k), one(texture2D(d, t).ORDER, k));\n"
  "#else\n"
  "  mediump vec4 two = texture2D(c, t).ORDER; mediump vec2 e = x - 4.0 * floor(x * 0.25) < 1.5 ? two.rg : two.ba;\n"
  "#endif\n"
  "#else\n"
  "  mediump float l = texture2D(y, t).r;\n"
  "#ifdef PLANAR\n"
  "  mediump vec2 e = vec2(texture2D(c, t).r, texture2D(d, t).r);\n"
  "#else\n"
  "  mediump vec2 e = texture2D(c, t).ra;\n"
  "#endif\n"
  "#endif\n"
  "  l = (l - 0.0627) * 1.1644; e -= 0.502;\n"
  "  gl_FragColor = vec4(l + 1.596 * e.y, l - 0.3918 * e.x - 0.813 * e.y, l + 2.0172 * e.x, 1.0);\n"
  "}\n";
static const char *const way_text[WAYS] = { "", "#define PACKED\n#define ORDER rgba\n", "#define PACKED\n#define ORDER bgra\n" };

static const char web_fragment[] =                       /* its bytes are blue, green, red, nothing */
  "uniform sampler2D y; varying highp vec2 v, t;"
  "void main() { gl_FragColor = vec4(texture2D(y, v).bgr, 1.0); }";

static unsigned shader(unsigned kind, const char *const *text, int texts)
{
  static char why[256];
  int ok = 0;
  unsigned s = glCreateShader(kind);
  glShaderSource(s, texts, text, 0);
  glCompileShader(s);
  glGetShaderiv(s, COMPILED, &ok);
  if (!ok) { glGetShaderInfoLog(s, sizeof why, 0, why); LOGE("[screen] shader: %s", why); }
  return ok ? s : 0;
}

static unsigned make(const char *const *fragment, int texts)
{
  static const char *const vertex[] = { vertex_text };
  int ok = 0;
  unsigned v = shader(VERTEX, vertex, 1), f = shader(FRAGMENT, fragment, texts);
  if (!v || !f) { LOGE("[screen] a shader does not compile"); return 0; }
  unsigned p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glBindAttribLocation(p, 0, "p");
  glLinkProgram(p);
  glGetProgramiv(p, LINKED, &ok);
  if (!ok) { LOGE("[screen] the shaders do not link"); return 0; }
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "y"), 0);
  glUniform1i(glGetUniformLocation(p, "c"), 1);
  glUniform1i(glGetUniformLocation(p, "d"), 2);
  return p;
}

static int make_ways(int kind)                         /* 0: not even the plain one */
{
  program = programs[kind];
  for (int k = 0; k < WAYS && (program[k] || !k || program[0]); k++) {
    const char *const text[] = { kind & 1 ? "#define PLANAR\n" : "", way_text[k], fragment_text };
    if (!program[k]) program[k] = make(text, 3);
  }
  return program[0] != 0;
}

static int set_up(void)
{
  static const char *const web[] = { web_fragment };
  web_program = make(web, 1);
  glGenTextures(3 * WAYS + 1, texture);
  for (int i = 0; i < 3 * WAYS + 1; i++) {
    int filter = i < 3 || i == 3 * WAYS ? LINEAR : NEAREST;
    glBindTexture(TEXTURE_2D, texture[i]);
    glTexParameteri(TEXTURE_2D, MIN, filter);
    glTexParameteri(TEXTURE_2D, MAG, filter);
    glTexParameteri(TEXTURE_2D, WRAP_S, CLAMP);
    glTexParameteri(TEXTURE_2D, WRAP_T, CLAMP);
  }
  int samples = 0;
  const char *name = glGetString(RENDERER), *e = glGetString(EXTENSIONS);
  glGetIntegerv(SAMPLES, &samples);
  LOG("[screen] set up, %s, %d samples a point, OpenGL error %u", name ? name : "?", samples, glGetError());
  while (e && *e) {
    char part[161];
    int n = 0;
    while (n < 160 && *e) part[n++] = *e++;
    part[n] = 0;
    LOG("[screen] can: %s", part);
  }
  return 1;
}

/* the textures of a way: 0 brightness, 1 colour, 2 the second colour if it is a plane of its own. do_it: MAKE them, FILL them, or only BIND them */
enum { BIND, FILL, MAKE };
static void hand_over(int k, int plane, const video_picture *p, int do_it)
{
  static const unsigned four[WAYS] = { 0, RGBA, BGRA };
  int pairs = plane && !p->v, row = plane ? p->uv_row : p->row, w = k ? row / 4 : pairs ? row / 2 : row, h = plane ? p->h / 2 : p->h;
  unsigned form = k ? four[k] : pairs ? LUMINANCE_ALPHA : LUMINANCE;
  glActiveTexture(TEXTURE0 + (unsigned)plane);
  glBindTexture(TEXTURE_2D, texture[3 * k + plane]);
  if (do_it == MAKE) glTexImage2D(TEXTURE_2D, 0, (int)form, w, h, 0, form, UNSIGNED_BYTE, 0);
  if (do_it == FILL) glTexSubImage2D(TEXTURE_2D, 0, 0, 0, w, h, form, UNSIGNED_BYTE, plane ? plane == 2 ? p->v : p->u : p->y);
}

void screen_draw(void)
{
  static const float corners[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
  static const unsigned switches[] = { BLEND, DEPTH, SCISSOR, CULL, STENCIL };
  int w = pw, h = ph, cw = 0, ch = 0, view[4], prog, buffer, unit, bound[3], attrib, align;
  unsigned char on[5];
  static video_picture p;
  timing = 0;
  if (state < 0 || w <= 0 || h <= 0) return;
  int web = pweb;
  const u32 *page = web ? web_take(&cw, &ch, &p.fresh) : 0;
  if (web ? !page || cw != w || ch != h : !video_take(&p)) return;      /* the page's place has just changed: its next picture fits */
  u32 t = GetTickCount();

  glGetIntegerv(VIEWPORT, view);
  glGetIntegerv(PROGRAM, &prog);
  glGetIntegerv(ARRAY_BINDING, &buffer);
  glGetIntegerv(ACTIVE, &unit);
  glGetIntegerv(ALIGNMENT, &align);
  for (unsigned i = 3; i--; ) { glActiveTexture(TEXTURE0 + i); glGetIntegerv(TEX_BINDING, &bound[i]); }
  glGetVertexAttribiv(0, ATTRIB_ENABLED, &attrib);
  for (int i = 0; i < 5; i++) if ((on[i] = glIsEnabled(switches[i]))) glDisable(switches[i]);

  asked = GetTickCount() - t;

  int first = !state;
  if (first) state = set_up();
  if (state > 0 && (!web || web_program)) {
    glPixelStorei(ALIGNMENT, 4);
    if (web) {
      glUseProgram(web_program);
      glBindTexture(TEXTURE_2D, texture[3 * WAYS]);
      if (cw != web_w || ch != web_h) glTexImage2D(TEXTURE_2D, 0, RGBA, cw, ch, 0, RGBA, UNSIGNED_BYTE, page);
      else if (p.fresh) glTexSubImage2D(TEXTURE_2D, 0, 0, 0, cw, ch, RGBA, UNSIGNED_BYTE, page);
      web_w = cw; web_h = ch;
      web_taken();
    } else {
      int planes = p.v ? 3 : 2, kind = p.v != 0;
      if (kind != last_kind) {
        if (!make_ways(kind)) state = -1;
        last_kind = kind;
      }
      if (p.w != tex.w || p.h != tex.h || p.row != tex.row || p.uv_row != tex.uv_row || !p.v != !tex.v) {
        p.fresh = 1;
        for (int i = 0; i < 16 && glGetError(); i++) ;
        for (int k = 0; k < WAYS; k++) {
          for (int c = 0; c < planes; c++) hand_over(k, c, &p, MAKE);
          unsigned e = glGetError();
          LOG("[screen] textures for %dx%d in rows of %d, %d planes, %s: OpenGL error %u", p.w, p.h, p.row, planes, way_name[k], e);
          if (e && k && ways > k) { ways = k; way = 0; }      /* the unit cannot do this one */
        }
        tex = p;
      }
      for (int k = 1; k < ways; k++) if (!program[k]) { ways = k; way = 0; }
      if (p.fresh) drawn_way = !(p.row & 3) && !(p.uv_row & 3) && way < ways ? way : 0;
      int send = p.fresh;
      for (; send && !(proven >> drawn_way & 1); drawn_way = 0) {     /* a way that is refused would seem to be the quickest */
        for (int i = 0; i < 16 && glGetError(); i++) ;      /* what was left by others is not this way's */
        for (int c = 0; c < planes; c++) hand_over(drawn_way, c, &p, FILL);
        unsigned e = glGetError();
        if (e) LOGE("[screen] %s: OpenGL error %u", way_name[drawn_way], e);
        if (!e || !drawn_way) { proven |= 1 << drawn_way; send = 0; break; }
        ways = drawn_way; way = 0;
      }
      unsigned with = program[drawn_way];
      float size[2] = { (float)p.w, (float)p.h }, share = (float)p.w / (float)p.row;
      glUseProgram(with);
      glUniform2fv(glGetUniformLocation(with, "size"), 1, size);
      glUniform1fv(glGetUniformLocation(with, "share"), 1, &share);
      for (int c = planes; c--; ) hand_over(drawn_way, c, &p, send ? FILL : BIND);
    }
    handed = GetTickCount() - t - asked;
    glViewport(px, view[3] - py - h, w, h);            /* OpenGL counts from the bottom */
    glBindBuffer(ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, FLOAT, 0, 0, corners);
    glDrawArrays(TRIANGLE_STRIP, 0, 4);
    if (p.fresh && !web) screen_drawn++;
    if (first) LOG("[screen] first picture drawn at %d,%d %dx%d, window %dx%d, OpenGL error %u", px, py, w, h, view[2], view[3], glGetError());
  }

  if (!attrib) glDisableVertexAttribArray(0);
  for (int i = 0; i < 5; i++) if (on[i]) glEnable(switches[i]);
  glPixelStorei(ALIGNMENT, align);
  for (unsigned i = 3; i--; ) { glActiveTexture(TEXTURE0 + i); glBindTexture(TEXTURE_2D, (unsigned)bound[i]); }
  glActiveTexture((unsigned)unit);
  glBindBuffer(ARRAY_BUFFER, (unsigned)buffer);
  glUseProgram((unsigned)prog);
  glViewport(view[0], view[1], view[2], view[3]);
  if (p.fresh && !web && !first) { began = t; timing = state > 0; }
}
