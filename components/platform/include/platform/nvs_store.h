#pragma once
#include "hub/store.h"

namespace platform {

// Implementazione di hub::IKeyValueStore su NVS (blob nel namespace indicato).
class NvsStore : public hub::IKeyValueStore {
 public:
  explicit NvsStore(const char *ns) : ns_(ns) {}
  bool get(const std::string &key, std::string &value) override;
  bool set(const std::string &key, const std::string &value) override;
  bool erase(const std::string &key) override;
  bool erase_all();

 private:
  const char *ns_;
};

}  // namespace platform
