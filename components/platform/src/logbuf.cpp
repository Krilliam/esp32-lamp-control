#include "platform/logbuf.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

namespace platform {

static constexpr int LINES = 120;
static constexpr int LINE_LEN = 150;
static char *s_lines = nullptr;  // LINES * LINE_LEN
static uint32_t s_seq = 0;       // numero della prossima riga
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_orig = nullptr;
static char s_partial[LINE_LEN];
static int s_partial_len = 0;

static void push_line(const char *txt, int len) {
  while (len > 0 && (txt[len - 1] == '\n' || txt[len - 1] == '\r')) --len;
  if (len <= 0) return;
  if (len >= LINE_LEN) len = LINE_LEN - 1;
  taskENTER_CRITICAL(&s_mux);
  char *dst = s_lines + (s_seq % LINES) * LINE_LEN;
  memcpy(dst, txt, len);
  dst[len] = 0;
  s_seq++;
  taskEXIT_CRITICAL(&s_mux);
}

static int log_hook(const char *fmt, va_list args) {
  char buf[LINE_LEN];
  va_list copy;
  va_copy(copy, args);
  int n = vsnprintf(buf, sizeof(buf), fmt, copy);
  va_end(copy);
  int ret = s_orig ? s_orig(fmt, args) : vprintf(fmt, args);
  if (n > 0 && s_lines) {
    if (n >= (int) sizeof(buf)) n = sizeof(buf) - 1;
    // ESP_LOG emette una riga per chiamata, terminata da \n; gestiamo comunque i frammenti
    bool complete = buf[n - 1] == '\n';
    if (!complete || s_partial_len) {
      int room = LINE_LEN - 1 - s_partial_len;
      int c = n < room ? n : room;
      memcpy(s_partial + s_partial_len, buf, c);
      s_partial_len += c;
      if (complete || s_partial_len >= LINE_LEN - 1) {
        push_line(s_partial, s_partial_len);
        s_partial_len = 0;
      }
    } else {
      push_line(buf, n);
    }
  }
  return ret;
}

void logbuf_init() {
  if (s_lines) return;
  s_lines = (char *) calloc(LINES, LINE_LEN);
  s_orig = esp_log_set_vprintf(log_hook);
}

std::string logbuf_json(uint32_t since) {
  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "lines");
  char line[LINE_LEN];
  uint32_t end;
  taskENTER_CRITICAL(&s_mux);
  end = s_seq;
  taskEXIT_CRITICAL(&s_mux);
  uint32_t first = end > LINES ? end - LINES : 0;
  if (since < first) since = first;
  for (uint32_t i = since; i < end; ++i) {
    taskENTER_CRITICAL(&s_mux);
    memcpy(line, s_lines + (i % LINES) * LINE_LEN, LINE_LEN);
    taskEXIT_CRITICAL(&s_mux);
    line[LINE_LEN - 1] = 0;
    cJSON_AddItemToArray(arr, cJSON_CreateString(line));
  }
  cJSON_AddNumberToObject(root, "next", end);
  char *s = cJSON_PrintUnformatted(root);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(root);
  return out;
}

}  // namespace platform
