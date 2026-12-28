/* api.c - the service's address for the screen: HTTP on 127.0.0.1, JSON answers, one request for each connection.
 *
 *   GET  /api/state                 places, settings, what is going on; the screen asks every second or two while it is seen
 *   GET  /api/forecast              the forecast of the selected place, as Open-Meteo sent it; new when "stamp" of the state is
 *   GET  /api/overview              the weather now in all places; asked for with POST /api/overview
 *   GET  /api/search?q=             places from the table; nothing goes online
 *   GET  /api/found                 what POST /api/find?q= found on the internet
 *   GET  /api/log                   the end of the service's log
 *   POST /api/online?on=0|1  /api/refresh  /api/set?key=&value=
 *   POST /api/add?name=&sub=&lat=&lon=  /api/add/car  /api/select?id=  /api/remove?id=         (positions in thousandths of a degree) */
#include "app.h"
#include "platform/platform.h"

/* the value of one parameter, decoded; 0 if it is not there */
static int query(const char *q, const char *key, char *out, u32 cap)
{
  u32 klen = st_len(key);
  out[0] = 0;
  while (q && *q) {
    if (st_starts(q, key) && q[klen] == '=') {
      u32 n = 0;
      for (q += klen + 1; *q && *q != '&' && n + 1 < cap; q++) {
        if (*q == '%' && st_hexval(q[1]) >= 0 && st_hexval(q[2]) >= 0) { out[n++] = (char)(st_hexval(q[1]) * 16 + st_hexval(q[2])); q += 2; }
        else out[n++] = *q == '+' ? ' ' : *q;
      }
      if (*q && *q != '&') {                           /* cut: not in the middle of a letter */
        while (n && ((u8)out[n - 1] & 0xC0) == 0x80) n--;
        if (n && ((u8)out[n - 1] & 0x80)) n--;
      }
      out[n] = 0;
      return 1;
    }
    while (*q && *q != '&') q++;
    if (*q) q++;
  }
  return 0;
}

static int number(const char *q, const char *key, int dflt)
{
  char t[20];
  u32 v;
  if (!query(q, key, t, sizeof t)) return dflt;
  if (!st_parse_u32(t[0] == '-' ? t + 1 : t, &v) || v > 0x7fffffffu) return dflt;
  return t[0] == '-' ? -(int)v : (int)v;
}

static void result(st_buf *b, const char *error)
{
  if (!error) { sb_str(b, "{\"ok\":true}"); return; }
  sb_str(b, "{\"ok\":false,\"error\":"); sb_json(b, error); sb_str(b, "}");
}

static void log_json(st_buf *b)
{
  char p[340], *text;
  u32 n = 0, from;
  st_fmt(p, sizeof p, "%s\\weather.log", g_data);
  text = pl_read_all(p, &n, 1u << 20);
  from = n > 6000 ? n - 6000 : 0;
  while (text && from && from < n && text[from - 1] != '\n') from++;
  sb_str(b, "{\"text\":"); sb_json(b, text ? text + from : ""); sb_str(b, "}");
  pl_free(text);
}

static int g_png;                                     /* the answer is a picture, not JSON */

/* 1: b holds the answer */
static int get(const char *path, const char *q, st_buf *b)
{
  char text[80];
  if (st_eq(path, "/api/state")) { weather_shown(); weather_state_json(b); }
  else if (st_eq(path, "/api/forecast")) weather_forecast_json(b);
  else if (st_eq(path, "/api/overview")) weather_overview_json(b);
  else if (st_eq(path, "/api/search")) { query(q, "q", text, sizeof text); sb_str(b, "{\"results\":"); places_search(text, b, 8); sb_str(b, "}"); }
  else if (st_eq(path, "/api/found")) weather_found_json(b);
  else if (st_eq(path, "/api/log")) log_json(b);
  else if (st_eq(path, "/api/radar")) radar_json(b, (u32)number(q, "zoom", 0));
  else if (st_eq(path, "/api/radar/names")) radar_names_json(b);
  else if (st_eq(path, "/api/radar/picture")) { query(q, "of", text, sizeof text); g_png = radar_picture(text, (u32)number(q, "id", 0), b); return g_png; }
  else return 0;
  return 1;
}

/* 0: done, or why not; *known 0: no such address */
static const char *post(const char *path, const char *q, int *known)
{
  char a[80], b[100];
  *known = 1;
  if (st_eq(path, "/api/online")) return weather_online(number(q, "on", 0) == 1);
  if (st_eq(path, "/api/refresh")) return weather_refresh();
  if (st_eq(path, "/api/overview")) return weather_overview();
  if (st_eq(path, "/api/set")) { query(q, "key", a, sizeof a); query(q, "value", b, sizeof b); return weather_set(a, b); }
  if (st_eq(path, "/api/find")) { query(q, "q", a, sizeof a); return weather_find(a); }
  if (st_eq(path, "/api/add")) { query(q, "name", a, 72); query(q, "sub", b, 96); return weather_add(a, b, number(q, "lat", NOWHERE), number(q, "lon", NOWHERE)); }
  if (st_eq(path, "/api/add/car")) return weather_add_car();
  if (st_eq(path, "/api/select")) return weather_select((u32)number(q, "id", 0));
  if (st_eq(path, "/api/remove")) return weather_remove((u32)number(q, "id", 0));
  *known = 0;
  return "Unknown address.";
}

static void handle(int s)
{
  static char req[4096];
  char head[200], *path, *q, *end;
  u32 n = 0;
  st_buf out;
  int is_post, status = 200, known = 1;
  for (;;) {                                           /* up to the end of the headers; nothing here has a body */
    int r = pl_recv(s, req + n, (u32)(sizeof req - 1 - n), 5000);
    if (r <= 0) return;
    n += (u32)r;
    req[n] = 0;
    if (st_find(req, "\r\n\r\n")) break;
    if (n >= sizeof req - 1) return;
  }
  is_post = st_starts(req, "POST ");
  if (!is_post && !st_starts(req, "GET ")) return;
  path = req + (is_post ? 5 : 4);
  for (end = path; *end && *end != ' ' && *end != '\r' && *end != '\n'; end++) {}
  *end = 0;
  for (q = path; *q && *q != '?'; q++) {}
  if (*q) *q++ = 0;
  sb_init(&out); g_png = 0;
  if (is_post) { const char *e = post(path, q, &known); result(&out, e); if (!known) status = 404; }
  else if (!get(path, q, &out)) { sb_free(&out); sb_init(&out); status = 404; result(&out, "There is nothing at that address."); }
  if (out.failed) { sb_free(&out); sb_init(&out); status = 500; result(&out, "Not enough memory."); }
  n = (u32)st_fmt(head, sizeof head, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", status, status == 200 ? "OK" : "Error", g_png ? "image/png" : "application/json; charset=utf-8", out.len);
  if (pl_send(s, head, n) == 0 && out.len) pl_send(s, out.p, out.len);
  sb_free(&out);
}

int api_serve(u16 port)
{
  int ls = pl_listen_loopback(port);
  if (ls < 0) { pl_log("cannot listen on 127.0.0.1:%u", (u32)port); return -1; }
  pl_log("listening on 127.0.0.1:%u", (u32)port);
  for (;;) {
    int s = pl_accept(ls, 1000);
    if (s == -2) continue;
    if (s < 0) { pl_sleep(200); continue; }
    handle(s);
    pl_closesock(s);
  }
}
