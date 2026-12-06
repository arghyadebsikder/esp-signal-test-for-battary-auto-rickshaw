#include "json_util.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// ---- writer ---------------------------------------------------------------------
void JsonBuf::raw(const char* s) {
  size_t n = strlen(s);
  if (len_ + n + 1 > cap_) { over_ = true; return; }
  memcpy(b_ + len_, s, n + 1);
  len_ += n;
}

void JsonBuf::ch(char c) {
  if (len_ + 2 > cap_) { over_ = true; return; }
  b_[len_++] = c;
  b_[len_] = 0;
}

void JsonBuf::sep() {
  if (len_ == 0) return;
  char l = b_[len_ - 1];
  if (l != '{' && l != '[' && l != ':' && l != ',') ch(',');
}

void JsonBuf::key(const char* k) { sep(); ch('"'); raw(k); raw("\":"); }

void json_escape_append(JsonBuf& out, const char* s) {
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    switch (c) {
      case '"':  out.raw("\\\""); break;
      case '\\': out.raw("\\\\"); break;
      case '\n': out.raw("\\n"); break;
      case '\r': out.raw("\\r"); break;
      case '\t': out.raw("\\t"); break;
      default:
        if (c < 0x20) { char u[8]; snprintf(u, sizeof(u), "\\u%04x", c); out.raw(u); }
        else out.ch((char)c);
    }
  }
}

void JsonBuf::str(const char* s) { sep(); ch('"'); json_escape_append(*this, s ? s : ""); ch('"'); }

void JsonBuf::num(double v, int decimals) {
  sep();
  if (!isfinite(v)) v = 0;                       // JSON has no NaN / Infinity
  char t[40];
  snprintf(t, sizeof(t), "%.*f", decimals, v);
  raw(t);
}

void JsonBuf::integer(long v) { sep(); char t[24]; snprintf(t, sizeof(t), "%ld", v); raw(t); }

// ---- reader ---------------------------------------------------------------------
static const char* skip_ws(const char* p) { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++; return p; }

// p points at the opening quote; returns the char after the closing quote (or nullptr).
static const char* skip_string(const char* p) {
  if (*p != '"') return nullptr;
  for (p++; *p; p++) {
    if (*p == '\\' && p[1]) { p++; continue; }
    if (*p == '"') return p + 1;
  }
  return nullptr;
}

// p points at a value; returns the char after it (strings, nested {} / [], scalars).
static const char* skip_value(const char* p) {
  p = skip_ws(p);
  if (*p == '"') return skip_string(p);
  if (*p == '{' || *p == '[') {
    int depth = 0;
    while (*p) {
      if (*p == '"') { p = skip_string(p); if (!p) return nullptr; continue; }
      if (*p == '{' || *p == '[') depth++;
      if (*p == '}' || *p == ']') { depth--; if (depth == 0) return p + 1; }
      p++;
    }
    return nullptr;
  }
  while (*p && *p != ',' && *p != '}' && *p != ']') p++;
  return p;
}

// Finds the value of a top-level key; val = first char of the value (after spaces).
static bool find(const char* json, const char* key, const char*& val) {
  if (!json) return false;
  const char* p = skip_ws(json);
  if (*p != '{') return false;
  p = skip_ws(p + 1);
  const size_t kl = strlen(key);
  while (*p && *p != '}') {
    if (*p != '"') return false;
    const char* ks = p + 1;
    const char* ke = skip_string(p);
    if (!ke) return false;
    const bool match = (size_t)(ke - 1 - ks) == kl && strncmp(ks, key, kl) == 0;
    p = skip_ws(ke);
    if (*p != ':') return false;
    p = skip_ws(p + 1);
    if (match) { val = p; return true; }
    p = skip_value(p);
    if (!p) return false;
    p = skip_ws(p);
    if (*p == ',') p = skip_ws(p + 1);
  }
  return false;
}

bool json_has(const char* json, const char* key) { const char* v; return find(json, key, v); }

bool json_get_num(const char* json, const char* key, double& out) {
  const char* v;
  if (!find(json, key, v)) return false;
  char* end;
  double d = strtod(v, &end);
  if (end == v || !isfinite(d)) return false;     // missing, "text", null ...
  out = d;
  return true;
}

bool json_get_bool(const char* json, const char* key, bool& out) {
  const char* v;
  if (!find(json, key, v)) return false;
  if (strncmp(v, "true", 4) == 0) { out = true; return true; }
  if (strncmp(v, "false", 5) == 0) { out = false; return true; }
  return false;
}

bool json_get_str(const char* json, const char* key, char* out, size_t cap) {
  const char* v;
  if (cap == 0) return false;
  out[0] = 0;
  if (!find(json, key, v) || *v != '"') return false;
  size_t n = 0;
  for (const char* p = v + 1; *p && *p != '"'; p++) {
    char c = *p;
    if (c == '\\' && p[1]) {
      p++;
      switch (*p) {
        case 'n': case 'r': case 't': c = ' '; break;
        case 'u': c = '?'; if (p[1] && p[2] && p[3] && p[4]) p += 4; break;   // non-ASCII: placeholder
        default: c = *p;                         // \" \\ \/
      }
    }
    if (n + 1 < cap) out[n++] = c;
  }
  out[n] = 0;
  return true;
}
