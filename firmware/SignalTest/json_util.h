// json_util.h - the tiny amount of JSON this project needs, with no library.
//  * JsonBuf: bounded writer (no heap churn; one buffer reused for every message).
//  * json_get_*: read top-level fields of a flat object such as {"id":"a1","op":"zero","amps":5}.
// No Arduino headers, so it can be unit-tested on the host.
#pragma once
#include <stddef.h>

class JsonBuf {
 public:
  void   init(char* buf, size_t cap) { b_ = buf; cap_ = cap; clear(); }
  void   clear() { len_ = 0; over_ = false; if (b_) b_[0] = 0; }
  bool   overflowed() const { return over_; }
  const char* c_str() const { return b_; }
  size_t size() const { return len_; }

  void raw(const char* s);                       // append as is
  void ch(char c);
  void open(char c) { sep(); ch(c); }            // '{' or '['
  void close(char c) { ch(c); }                  // '}' or ']'
  void key(const char* k);                       // "k": (adds the comma if needed)
  void str(const char* s);                       // "escaped string"
  void num(double v, int decimals);              // non-finite values become 0
  void integer(long v);

  // key + value shortcuts
  void kv_s(const char* k, const char* v) { key(k); str(v); }
  void kv_f(const char* k, double v, int dec) { key(k); num(v, dec); }
  void kv_i(const char* k, long v) { key(k); integer(v); }
  void kv_b(const char* k, bool v) { key(k); raw(v ? "true" : "false"); }

  // array element shortcuts
  void el_i(long v) { sep(); integer(v); }
  void el_f(double v, int dec) { sep(); num(v, dec); }

 private:
  void sep();                                    // comma unless right after '{' '[' ':' or empty
  char*  b_ = nullptr;
  size_t cap_ = 0, len_ = 0;
  bool   over_ = false;
};

// Escape for embedding inside a JSON string (used by str()).
void json_escape_append(JsonBuf& out, const char* s);

// Top-level field lookup. Strings and nested values are skipped correctly, so a
// quoted text that merely contains "op": cannot be mistaken for a key.
bool json_get_num(const char* json, const char* key, double& out);
bool json_get_bool(const char* json, const char* key, bool& out);
// Copies the unescaped string value into out (always NUL-terminated, truncated to cap-1).
bool json_get_str(const char* json, const char* key, char* out, size_t cap);
// True if the key exists at all (any value type).
bool json_has(const char* json, const char* key);
