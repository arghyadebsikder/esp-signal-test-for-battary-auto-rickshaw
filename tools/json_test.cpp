// Host test for json_util.cpp.
// g++ -std=c++17 -I../firmware/SignalTest json_test.cpp ../firmware/SignalTest/json_util.cpp -o /tmp/json_test && /tmp/json_test
#include "json_util.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main() {
  const char* j = "{\"id\":\"a1\",\"note\":\"has \\\"op\\\":\\\"evil\\\" inside\",\"op\":\"record\",\"throttle\":30.5,\"nested\":{\"op\":\"x\",\"a\":[1,2,{\"op\":3}]},\"on\":true,\"tach\":\"abc\"}";
  char s[64]; double d; bool b;
  CHECK(json_get_str(j, "op", s, sizeof(s)) && !strcmp(s, "record"));       // not fooled by the note or nested objects
  CHECK(json_get_str(j, "id", s, sizeof(s)) && !strcmp(s, "a1"));
  CHECK(json_get_str(j, "note", s, sizeof(s)) && !strcmp(s, "has \"op\":\"evil\" inside"));
  CHECK(json_get_num(j, "throttle", d) && fabs(d - 30.5) < 1e-9);
  CHECK(!json_get_num(j, "tach", d) && json_has(j, "tach"));                 // present but not a number
  CHECK(!json_has(j, "missing"));
  CHECK(json_get_bool(j, "on", b) && b);
  CHECK(!json_get_num("not json", "a", d));
  CHECK(!json_get_num("{\"a\":", "a", d));

  char buf[256];
  JsonBuf o; o.init(buf, sizeof(buf));
  o.open('{'); o.kv_s("a", "x\"y\n"); o.kv_f("b", NAN, 2); o.kv_i("c", -5);
  o.key("arr"); o.open('['); o.el_i(1); o.el_i(2); o.open('{'); o.kv_b("t", true); o.close('}'); o.close(']');
  o.key("o"); o.open('{'); o.kv_f("z", 1.5, 1); o.close('}'); o.close('}');
  printf("%s\n", o.c_str());
  CHECK(!strcmp(o.c_str(), "{\"a\":\"x\\\"y\\n\",\"b\":0.00,\"c\":-5,\"arr\":[1,2,{\"t\":true}],\"o\":{\"z\":1.5}}"));
  char tiny[16]; JsonBuf t; t.init(tiny, sizeof(tiny)); t.raw("0123456789012345678");
  CHECK(t.overflowed());
  printf(fails ? "RESULT: %d FAILED\n" : "RESULT: ALL PASSED\n", fails);
  return fails != 0;
}
