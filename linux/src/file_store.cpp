#include "file_store.h"
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include "esp_log.h"

namespace lh {

bool read_file(const std::string &path, std::string &out) {
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) return false;
  out.clear();
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
  fclose(f);
  return true;
}

bool write_file_atomic(const std::string &path, const std::string &data) {
  std::string tmp = path + ".tmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) return false;
  bool ok = write(fd, data.data(), data.size()) == (ssize_t) data.size();
  ok = ok && fsync(fd) == 0;  // la scheda SD perdona poco le interruzioni di corrente
  close(fd);
  if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}

bool FileStore::get(const std::string &key, std::string &value) { return read_file(path(key), value); }

bool FileStore::set(const std::string &key, const std::string &value) {
  bool ok = write_file_atomic(path(key), value);
  if (!ok) ESP_LOGE("store", "scrittura di %s fallita", path(key).c_str());
  return ok;
}

bool FileStore::erase(const std::string &key) { return unlink(path(key).c_str()) == 0; }

}  // namespace lh
