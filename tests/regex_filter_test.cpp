// Standalone test for the SDK-free regex filter (no AMBuild needed). From the repo root:
//   g++ -std=c++17 -O2 -w -Isrc -Ithird_party/re2 tests/regex_filter_test.cpp src/regex_filter.cpp \
//       third_party/re2/re2/*.cc third_party/re2/util/{rune,strutil}.cc -o /tmp/rf_test -pthread && /tmp/rf_test
#include "regex_filter.h"
#include <cstdio>
#include <cassert>
#include <fstream>
#include <thread>
#include <atomic>
using namespace cleaner;
static void W(const char* p, const char* s){ std::ofstream o(p, std::ios::binary); o << s; }
int main(){
  RegexFilter f;
  W("/tmp/a.cfg", "\xEF\xBB\xBF// comment\r\n.*DataTable warning.*\r\n\r\n.*Create\\(Fragments\\)FromFile.*\n[unclosed\n.*dup.*\n.*dup.*\n(?i).*CASE.*\n.*weapon\\ services.*\n.*\n");
  auto r = f.Load("/tmp/a.cfg");
  printf("opened=%d loaded=%zu failed=%zu dup=%zu\n", r.opened, r.loaded, r.failed, r.duplicates);
  for (auto& m : r.messages) printf("  msg: %s\n", m.c_str());
  assert(r.opened && r.failed==1 && r.duplicates==1);
  // BOM + CRLF handled: first pattern works
  assert(f.Matches("DataTable warning: foo bar\n"));
  assert(f.Matches("x CreateFragmentsFromFile\n") == true); // swallowed by '.*' line at the end anyway
  f.Load("/tmp/none.cfg");  // keep previous on failure
  assert(f.Count()==r.loaded);
  W("/tmp/b.cfg", "// only specific\n.*DataTable warning.*\n(?i).*case.*\n.*weapon\\ services.*\n.*multi\\nline.*\n");
  r = f.Load("/tmp/b.cfg");
  assert(r.loaded==4 && r.failed==0 && r.messages.empty());
  assert(f.Matches("DataTable warning: x\n"));
  assert(!f.Matches("DataTable error\n"));
  assert(f.Matches("hello CaSe there\n"));
  assert(f.Matches("weapon services didn't find\n"));
  assert(f.Matches("a multi\nline b\n"));        // dot_nl / embedded newline
  assert(!f.Matches("unrelated\n"));
  assert(!f.Matches(nullptr));
  auto s = f.Snapshot(); assert(s.size()==4 && s[0].hits==1);
  // concurrency: reload while matching
  std::atomic<bool> stop{false}; std::atomic<long> n{0};
  std::thread t1([&]{ while(!stop){ f.Matches("DataTable warning x\n"); f.Matches("zzz\n"); ++n; } });
  std::thread t2([&]{ while(!stop){ f.Matches("hello case\n"); } });
  for(int i=0;i<300;i++){ f.Load(i%2?"/tmp/a.cfg":"/tmp/b.cfg"); }
  stop=true; t1.join(); t2.join();
  f.Clear(); assert(f.Count()==0 && !f.Matches("DataTable warning\n"));
  printf("ALL OK (%ld matcher iterations during reloads)\n", n.load());
}
