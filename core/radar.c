/* radar.c - the rain radar: the pictures of the last hour from RainViewer, and the map that lies under them.
 *
 * Nothing is fetched before the radar page is opened, and nothing more once it is closed. RainViewer draws a picture around any
 * position, so it only gets that of the place, rounded as for the forecast. The map comes from the app's own content\map.bin
 * (tools/make-map.py) and the names on it from places.tsv: no map server learns anything. */
#include "app.h"
#include "platform/platform.h"
#include "net/net.h"

#define FRAMES 7                                      /* an hour, every ten minutes */
#define SIDE 748                                      /* of the map, in dots: as wide as the screen. RainViewer's 512 are shown as large */
#define PICTURE_MAX (600u << 10)
#define LIST_FRESH 180u                               /* seconds */
#define WANTED_MS 6000u                               /* the page asks every second or so */
#define KEEP_MS 60000u
#define WORLD 1048576.0                               /* the width of the world in map.bin */

typedef struct { u8 *p; u32 len; } picture;
typedef struct { u32 at; char path[72]; picture png; int bad; } frame;

static struct { int lat, lon, zoom; u32 id; } g_view = { NOWHERE, NOWHERE, 7, 0 };      /* the middle in thousandths of a degree; id: a new one with each change */
static int g_here_lat = NOWHERE, g_here_lon = NOWHERE;      /* the place itself: the car moves about in the picture */
static int g_zoom = 7;                                /* wanted */
static u32 g_asked_at, g_ever, g_list_at, g_wait_from, g_wait_ms, g_fails;
static frame g_frame[FRAMES];                         /* the oldest first */
static u32 g_frames;
static picture g_map, g_cover;
static int g_cover_bad;
static char g_host[80], g_error[200];

static void drop(picture *x) { pl_free(x->p); x->p = 0; x->len = 0; }
static int wanted(void) { return g_ever && pl_ticks() - g_asked_at < WANTED_MS; }
static int stopped(void) { return !wanted(); }

static void drop_pictures(void)
{
  u32 i;
  for (i = 0; i < g_frames; i++) { drop(&g_frame[i].png); g_frame[i].bad = 0; }
  drop(&g_map); drop(&g_cover); g_cover_bad = 0;
}

/* ---- the map -------------------------------------------------------------------------------------- */

static double ln(double x)
{
  double t, q, sum = 0;
  int e = 0, k;
  while (x >= 2) { x /= 2; e++; }
  while (x < 1) { x *= 2; e--; }
  t = (x - 1) / (x + 1); q = t * t;
  for (k = 17; k > 0; k -= 2) sum = sum * q + 1.0 / k;
  return 2 * t * sum + e * 0.69314718055994531;
}

/* the height on the Mercator map, from 0 at the top to 1 */
static double mercator(double lat)
{
  double s;
  if (lat > 85) lat = 85;
  if (lat < -85) lat = -85;
  s = cosine(90 - (lat < 0 ? -lat : lat));
  s = ln((1 + s) / (1 - s)) / (4 * 3.14159265358979324);
  return lat < 0 ? 0.5 + s : 0.5 - s;
}

static u32 crc_table[256];
static u32 crc(u32 c, const u8 *p, u32 n)
{
  u32 i, k;
  if (!crc_table[1]) for (i = 0; i < 256; i++) { u32 v = i; for (k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crc_table[i] = v; }
  for (c = ~c; n--; p++) c = crc_table[(c ^ *p) & 255] ^ (c >> 8);
  return ~c;
}
static void be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void chunk(st_buf *b, const char *kind, const u8 *p, u32 n)
{
  u8 w[4];
  be32(w, n); sb_add(b, w, 4); sb_add(b, kind, 4); if (n) sb_add(b, p, n);
  be32(w, crc(crc(0, (const u8 *)kind, 4), p, n)); sb_add(b, w, 4);
}

/* a PNG with four colours, not compressed: it never leaves the unit */
static int to_png(const u8 *dots, picture *out)
{
  static const u8 COLOURS[12] = { 0x14, 0x20, 0x2c, 0x33, 0x42, 0x48, 0x8a, 0x9a, 0xa4, 0x5c, 0x70, 0x7c };      /* water, land, border, coast */
  enum { ROW = (SIDE + 3) / 4 + 1 };
  u8 head[13], *z = pl_alloc(SIDE * (ROW + 5) + 6), *w = z;
  u32 x, y, a = 1, c = 0;
  st_buf b;
  if (!z) return -1;
  *w++ = 0x78; *w++ = 1;
  for (y = 0; y < SIDE; y++) {                         /* each row a stored block */
    u8 *row;
    *w++ = y == SIDE - 1; *w++ = ROW & 255; *w++ = ROW >> 8; *w++ = (u8)~(ROW & 255); *w++ = (u8)~(ROW >> 8);
    row = w; memset(row, 0, ROW); w += ROW;
    for (x = 0; x < SIDE; x++) row[1 + x / 4] |= (u8)(dots[y * SIDE + x] << (6 - 2 * (x & 3)));
    for (x = 0; x < ROW; x++) { a += row[x]; c += a; }
    a %= 65521; c %= 65521;
  }
  be32(w, c << 16 | a); w += 4;
  sb_init(&b);
  sb_add(&b, "\x89PNG\r\n\x1a\n", 8);
  be32(head, SIDE); be32(head + 4, SIDE); head[8] = 2; head[9] = 3; head[10] = head[11] = head[12] = 0;
  chunk(&b, "IHDR", head, 13); chunk(&b, "PLTE", COLOURS, 12); chunk(&b, "IDAT", z, (u32)(w - z)); chunk(&b, "IEND", 0, 0);
  pl_free(z);
  if (b.failed) { sb_free(&b); return -1; }
  out->p = (u8 *)b.p; out->len = b.len;
  return 0;
}

static int number(const u8 *p) { return (int)((u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24); }
static int small(const u8 *p) { return (int16_t)((u32)p[0] | (u32)p[1] << 8); }
static int below(double v) { int i = (int)v; return v < i ? i - 1 : i; }

static void border(u8 *dots, double x0, double y0, double x1, double y1)
{
  double dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
  int i, n;
  if ((x0 < 0 && x1 < 0) || (y0 < 0 && y1 < 0) || (x0 >= SIDE && x1 >= SIDE) || (y0 >= SIDE && y1 >= SIDE)) return;
  n = (int)(ax > ay ? ax : ay) + 1;
  for (i = 0; i <= n; i++) { int x = below(x0 + dx * i / n), y = below(y0 + dy * i / n); if (x >= 0 && y >= 0 && x < SIDE && y < SIDE) dots[y * SIDE + x] = 2; }
}

/* Land is what lies inside an odd number of edges: each edge turns over the dots to its right, first only noted in the dot it passes. */
static void edge(u8 *flip, double x0, double y0, double x1, double y1)
{
  int y, last;
  double step;
  if (y0 > y1) { double t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
  y = below(y0 + 0.5); last = below(y1 + 0.5) - 1;      /* the rows whose middle it passes */
  if (y > last || last < 0 || y >= SIDE) return;
  step = (x1 - x0) / (y1 - y0);
  if (y < 0) y = 0;
  if (last > SIDE - 1) last = SIDE - 1;
  for (; y <= last; y++) {
    double x = x0 + (y + 0.5 - y0) * step;
    if (x < SIDE) flip[y * SIDE + (x <= 0 ? 0 : (int)x)] ^= 1;
  }
}

static int draw_map(double lat, double lon, int zoom, picture *out)
{
  char path[340];
  u32 n = 0, count, i, k;
  u8 *map, *dots, *p, *end;
  int turn, rc = -1, x, y;
  double unit = (double)(1u << zoom) * SIDE / WORLD;      /* dots for each unit of the file */
  double left = (lon + 180) / 360 * WORLD - SIDE / 2 / unit, top = mercator(lat) * WORLD - SIDE / 2 / unit, wide = SIDE / unit;
  st_fmt(path, sizeof path, "%s\\content\\map.bin", g_app);
  map = (u8 *)pl_read_all(path, &n, 8u << 20);
  dots = pl_alloc(SIDE * SIDE);
  if (map && dots && n > 8 && st_starts((char *)map, "MAP1")) {
    memset(dots, 0, SIDE * SIDE);
    end = map + n; count = (u32)number(map + 4);
    for (k = 0; k < 2; k++) {                          /* land first, then the borders on it */
      for (p = map + 8, i = 0; i < count && end - p >= 32; i++) {
        u32 kind = (u32)number(p), points = (u32)number(p + 4);
        const u8 *box = p + 8, *q = p + 24;
        if (!points || points > (u32)(end - q - 4) / 4) break;
        p += 28 + 4 * points;
        if (kind == k) for (turn = -1; turn <= 1; turn++) {      /* the world goes on at both sides */
          double off = turn * WORLD - left, x0, y0;
          int gx = number(q), gy = number(q + 4);
          const u8 *s = q + 8;
          u32 j;
          if (number(box) + off > wide || number(box + 8) + off < 0 || number(box + 4) - top > wide || number(box + 12) - top < 0) continue;
          x0 = (gx + off) * unit; y0 = (gy - top) * unit;
          for (j = 1; j < points; j++, s += 4) {
            double x1, y1;
            gx += small(s); gy += small(s + 2);
            x1 = (gx + off) * unit; y1 = (gy - top) * unit;
            if (k) border(dots, x0, y0, x1, y1); else edge(dots, x0, y0, x1, y1);
            x0 = x1; y0 = y1;
          }
        }
      }
      if (!k) for (y = 0; y < SIDE; y++) { u8 in = 0, *row = dots + y * SIDE; for (x = 0; x < SIDE; x++) row[x] = in ^= row[x]; }
      if (!k) for (y = 0; y + 1 < SIDE; y++) { u8 *row = dots + y * SIDE; for (x = 0; x + 1 < SIDE; x++) if ((row[x] & 1) != (row[x + 1] & 1) || (row[x] & 1) != (row[x + SIDE] & 1)) row[x] = row[x] & 1 ? 3 : 0; }
    }
    rc = to_png(dots, out);
  } else pl_log("map.bin cannot be read");
  pl_free(map); pl_free(dots);
  return rc;
}

/* ---- the internet -------------------------------------------------------------------------------------- */

static int into_buf(void *ctx, const u8 *p, u32 n) { sb_add(ctx, p, n); return ((st_buf *)ctx)->failed; }

/* 0 ok, then b holds it */
static int fetch(const char *server, const char *host, const char *path, st_buf *b, u32 *status, char *err, u32 errcap)
{
  char url[400];
  st_sink s;
  u32 t = pl_ticks();
  int rc;
  sb_init(b);
  st_fmt(url, sizeof url, "%s%s%s", server ? server : "https://", server ? "" : host, path);
  memset(&s, 0, sizeof s);
  s.data = into_buf; s.ctx = b; s.max = PICTURE_MAX;
  http_background(stopped);
  rc = http_get(url, &s, err, errcap);
  if (rc == 0 && (b->failed || !b->len)) { rc = -1; st_copy(err, errcap, "The answer was not complete."); }
  *status = s.status;
  if (s.status >= 400) st_fmt(err, errcap, s.status == 429 ? "The radar service is asked too often (429)." : "The radar service answered %u.", s.status);
  if (rc) { if (wanted()) pl_log("%s: %s", host, err); sb_free(b); }
  else { sb_add(b, "", 1); b->len--; if (b->failed) { sb_free(b); return -1; } pl_log("%s: %u bytes in %u ms", host, s.got, pl_ticks() - t); }
  return rc;
}

static int is_png(const st_buf *b)                    /* and all of it, with sides of 512 */
{
  const u8 *p = (const u8 *)b->p;
  return b->len > 57 && !__builtin_memcmp(p, "\x89PNG\r\n\x1a\n", 8) && !__builtin_memcmp(p + 12, "IHDR\0\0\2\0\0\0\2\0", 12) && !__builtin_memcmp(p + b->len - 8, "IEND", 4);
}

static int plain(const char *s) { for (; *s; s++) if (!(st_isdigit(*s) || (st_lower(*s) >= 'a' && st_lower(*s) <= 'z') || *s == '/' || *s == '_' || *s == '-')) return 0; return 1; }

static void failed(const char *why)
{
  static const u32 WAIT[4] = { 4000, 10000, 30000, 60000 };
  if (!wanted()) return;
  st_copy(g_error, sizeof g_error, why); g_wait_from = pl_ticks(); g_wait_ms = WAIT[g_fails > 3 ? 3 : g_fails]; g_fails++;
}
static void worked(void) { g_error[0] = 0; g_fails = 0; g_wait_ms = 0; }

static void do_list(const char *server)
{
  static frame f[FRAMES];
  st_buf b;
  char err[260] = "", host[80] = "";
  js_arena a;
  js_node *o, *p, *q;
  u32 n = 0, all = 0, i, k, status;
  int rc = fetch(server, "api.rainviewer.com", "/public/weather-maps.json", &b, &status, err, sizeof err);
  memset(f, 0, sizeof f);
  if (!rc && js_sound(b.p, b.len) && (o = js_parse(b.p, b.len, &a)) != 0) {
    const char *h = js_str(o, "host", "");
    p = js_get(o, "radar"); p = p ? js_get(p, "past") : 0; p = p && p->type == JS_ARR ? p->child : 0;
    for (q = p; q; q = q->next) all++;
    for (; p; p = p->next, all--) {
      const char *path = js_str(p, "path", "");
      if (all > FRAMES || n == FRAMES || !st_starts(path, "/v2/radar/") || st_len(path) >= sizeof f[0].path || !plain(path)) continue;
      f[n].at = js_num(p, "time", 0); st_copy(f[n].path, sizeof f[n].path, path); n++;
    }
    /* only ever another one of theirs */
    if (st_starts(h, "https://") && st_len(h) - 8 < sizeof host && st_len(h) > 23 && st_eq(h + st_len(h) - 15, ".rainviewer.com")) {
      st_copy(host, sizeof host, h + 8);
      for (i = 0; host[i]; i++) if (!(st_isdigit(host[i]) || (host[i] >= 'a' && host[i] <= 'z') || host[i] == '.' || host[i] == '-')) { host[0] = 0; break; }
    }
    js_free(&a);
  }
  if (!rc) sb_free(&b);
  pl_lock();
  if (!n) failed(rc ? err : "The radar service has no pictures now.");
  else {
    for (i = 0; i < n; i++) for (k = 0; k < g_frames; k++) if (st_eq(f[i].path, g_frame[k].path)) { f[i].png = g_frame[k].png; f[i].bad = g_frame[k].bad; g_frame[k].png.p = 0; }
    for (k = 0; k < g_frames; k++) drop(&g_frame[k].png);
    memcpy(g_frame, f, sizeof f); g_frames = n;
    st_copy(g_host, sizeof g_host, host[0] ? host : "tilecache.rainviewer.com");
    g_list_at = pl_unix(); worked();
  }
  pl_unlock();
}

/* k: the picture of that time, or -1 for where there is no radar */
static void do_picture(const char *server, int k)
{
  char path[200], a[16], o[16], what[72], host[80], err[260] = "";
  st_buf b;
  u32 id, status;
  int rc;
  pl_lock();
  id = g_view.id; st_copy(host, sizeof host, g_host); st_copy(what, sizeof what, k < 0 ? "/v2/coverage/0" : g_frame[k].path);
  st_real(a, sizeof a, g_view.lat / 1000.0, 2); st_real(o, sizeof o, g_view.lon / 1000.0, 2);
  st_fmt(path, sizeof path, "%s/512/%d/%s/%s/%s.png", what, g_view.zoom, a, o, k < 0 ? "0/0_0" : "2/1_1");
  pl_unlock();
  rc = fetch(server, host, path, &b, &status, err, sizeof err);
  if (!rc && !is_png(&b)) { rc = -1; status = 404; st_copy(err, sizeof err, "The radar service sent something else than a picture."); sb_free(&b); }
  pl_lock();
  if (id == g_view.id) {
    if (!rc) {
      if (k < 0) { g_cover.p = (u8 *)b.p; g_cover.len = b.len; } else { g_frame[k].png.p = (u8 *)b.p; g_frame[k].png.len = b.len; }
      worked(); rc = 1;
    } else if (status == 404 || status == 410) {       /* this one will not come: the others may */
      if (k < 0) g_cover_bad = 1; else g_frame[k].bad = 1;
      st_copy(g_error, sizeof g_error, err);
    } else failed(err);
  }
  pl_unlock();
  if (!rc) sb_free(&b);                               /* the place or the zoom is another one by now */
}

/* one step, on the thread that does everything on the internet; 1: something was fetched */
int radar_work(const char *server, int lat, int lon, int may)
{
  int k, want = -2, make = 0, zoom;
  picture m = { 0, 0 };
  u32 id;
  pl_lock();
  if (!wanted() || lat == NOWHERE) {
    if (g_view.lat != NOWHERE && (!g_ever || pl_ticks() - g_asked_at > KEEP_MS)) { drop_pictures(); g_frames = 0; g_list_at = 0; g_view.lat = NOWHERE; g_view.id++; worked(); }
    pl_unlock();
    return 0;
  }
  g_here_lat = lat; g_here_lon = lon;
  /* as rounded for the forecast; the car takes the middle along only when it has come some way from it */
  lat = lat < 0 ? -((-lat + 5) / 10) * 10 : (lat + 5) / 10 * 10; lon = lon < 0 ? -((-lon + 5) / 10) * 10 : (lon + 5) / 10 * 10;
  { int most = 150 << (7 - g_view.zoom), dy = lat - g_view.lat, dx = lon - g_view.lon;
    if (g_view.lat == NOWHERE || g_view.zoom != g_zoom || dy > most || -dy > most || dx > most || -dx > most) {
      if (g_view.lat == NOWHERE || dy > most || -dy > most || dx > most || -dx > most) { g_view.lat = lat; g_view.lon = lon; }
      g_view.zoom = g_zoom; g_view.id++; drop_pictures(); worked();
    } }
  make = !g_map.p; id = g_view.id; lat = g_view.lat; lon = g_view.lon; zoom = g_view.zoom;
  pl_unlock();
  if (make) {
    u32 t = pl_ticks();
    int rc = draw_map(lat / 1000.0, lon / 1000.0, zoom, &m);
    pl_lock();
    if (rc) { static u8 none; m.p = pl_alloc(1); if (m.p) *m.p = none; m.len = 0; }      /* the radar works without it */
    if (id == g_view.id) { g_map = m; m.p = 0; }
    pl_unlock();
    pl_free(m.p);
    pl_log("the map was drawn in %u ms", pl_ticks() - t);
  }
  if (!may) return 0;
  pl_lock();
  if (g_wait_ms && pl_ticks() - g_wait_from < g_wait_ms) want = -2;
  else if (!g_list_at || pl_unix() - g_list_at > LIST_FRESH) want = -3;
  else {
    for (k = (int)g_frames - 1; k >= 0; k--) if (!g_frame[k].png.p && !g_frame[k].bad) { want = k; break; }
    if (!g_cover.p && !g_cover_bad && want != (int)g_frames - 1) want = -1;      /* the newest first, then where there is none, then the others */
  }
  pl_unlock();
  if (want == -2) return 0;
  if (want == -3) do_list(server); else do_picture(server, want);
  return 1;
}

/* ---- for the screen ---------------------------------------------------------------------------------------- */

void radar_json(st_buf *b, u32 zoom)
{
  u32 i, n = 0;
  int bad = 0;
  pl_lock();
  g_asked_at = pl_ticks(); g_ever = 1;
  if (zoom >= 5 && zoom <= 7) g_zoom = (int)zoom;
  sb_fmt(b, "{\"id\":%u,\"zoom\":%d,\"map\":%s,\"cover\":%s,\"lat\":", g_view.id, g_view.zoom, g_map.len ? "true" : "false", g_cover.p ? "true" : "false");
  if (g_view.lat == NOWHERE || g_view.zoom != g_zoom) sb_str(b, "null,\"lon\":null"); else { sb_real(b, g_view.lat / 1000.0, 3); sb_str(b, ",\"lon\":"); sb_real(b, g_view.lon / 1000.0, 3); }
  if (g_view.lat != NOWHERE) { sb_str(b, ",\"here\":["); sb_real(b, g_here_lat / 1000.0, 3); sb_str(b, ","); sb_real(b, g_here_lon / 1000.0, 3); sb_str(b, "]"); }
  sb_str(b, ",\"frames\":[");
  for (i = 0; i < g_frames; i++) { bad += g_frame[i].bad; if (g_frame[i].png.p) sb_fmt(b, n++ ? ",%u" : "%u", g_frame[i].at); }
  sb_fmt(b, "],\"all\":%u,\"error\":", g_frames - (u32)bad); sb_json(b, g_error); sb_str(b, "}");
  pl_unlock();
}

void radar_names_json(st_buf *b)
{
  int lat, lon, zoom;
  pl_lock(); lat = g_view.lat; lon = g_view.lon; zoom = g_view.zoom; sb_fmt(b, "{\"id\":%u,\"names\":", g_view.id); pl_unlock();
  if (lat == NOWHERE) sb_str(b, "[]"); else places_around(lat, lon, (180000 >> zoom), b, 70);
  sb_str(b, "}");
}

/* what: "map", "cover" or the time of a picture; only for the view that the screen means. 1: b holds a PNG */
int radar_picture(const char *what, u32 id, st_buf *b)
{
  const picture *x = 0;
  u32 i, at;
  pl_lock();
  if (id == g_view.id) {
    if (st_eq(what, "map")) x = &g_map;
    else if (st_eq(what, "cover")) x = &g_cover;
    else if (st_parse_u32(what, &at)) for (i = 0; i < g_frames; i++) if (g_frame[i].at == at) x = &g_frame[i].png;
    if (x && x->p && x->len) sb_add(b, x->p, x->len); else x = 0;
  }
  pl_unlock();
  return x != 0;
}
