#pragma once
// hub::IKeyValueStore su file: <dir>/<chiave>.json (scrittura atomica con rinomina).
#include <string>
#include "hub/store.h"

namespace lh {

class FileStore : public hub::IKeyValueStore {
 public:
  explicit FileStore(std::string dir) : dir_(std::move(dir)) {}
  bool get(const std::string &key, std::string &value) override;
  bool set(const std::string &key, const std::string &value) override;
  bool erase(const std::string &key) override;

 private:
  std::string path(const std::string &key) const { return dir_ + "/" + key + ".json"; }
  std::string dir_;
};

bool read_file(const std::string &path, std::string &out);
bool write_file_atomic(const std::string &path, const std::string &data);

}  // namespace lh
