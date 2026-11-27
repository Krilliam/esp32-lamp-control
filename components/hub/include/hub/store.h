#pragma once
// Memoria persistente chiave/valore (implementata con NVS in platform/nvs_store).
#include <string>

namespace hub {

class IKeyValueStore {
 public:
  virtual ~IKeyValueStore() = default;
  virtual bool get(const std::string &key, std::string &value) = 0;
  virtual bool set(const std::string &key, const std::string &value) = 0;
  virtual bool erase(const std::string &key) = 0;
};

}  // namespace hub
