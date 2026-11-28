#include "log.h"
#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>
#include "cJSON.h"
#include "esp_log.h"

static std::mutex s_mtx;
static std::deque<std::string> s_lines;
static uint32_t s_seq = 0;
static bool s_debug = false;
static const auto s_t0 = std::chrono::steady_clock::now();

void lh_log(char level, const char *tag, const char *fmt, ...) {
  if (level == 'D' && !s_debug) return;
  char msg[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  long ms = (long) std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - s_t0).count();
  char line[600];
  snprintf(line, sizeof(line), "%c (%ld) %s: %s", level, ms, tag, msg);
  std::lock_guard<std::mutex> l(s_mtx);
  fprintf(level == 'E' || level == 'W' ? stderr : stdout, "%s\n", line);
  fflush(level == 'E' || level == 'W' ? stderr : stdout);
  s_lines.push_back(line);
  if (s_lines.size() > 300) s_lines.pop_front();
  s_seq++;
}

namespace lh {

void log_set_debug(bool on) { s_debug = on; }

std::string log_json(uint32_t since) {
  std::lock_guard<std::mutex> l(s_mtx);
  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "lines");
  uint32_t first = s_seq - (uint32_t) s_lines.size();
  for (uint32_t i = since > first ? since : first; i < s_seq; ++i)
    cJSON_AddItemToArray(arr, cJSON_CreateString(s_lines[i - first].c_str()));
  cJSON_AddNumberToObject(root, "next", s_seq);
  char *s = cJSON_PrintUnformatted(root);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(root);
  return out;
}

}  // namespace lh
