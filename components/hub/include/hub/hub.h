#pragma once
// Logica applicativa dell'hub telecomandi: indipendente dall'hardware.
// - riceve i pacchetti dalla radio (process_adv) e li fa riconoscere ai driver di protocollo
// - mantiene i "rilevati", i telecomandi salvati, l'ultimo pulsante premuto
// - gestisce apprendimento e trasmissione (press)
// Tutti i metodi pubblici sono thread-safe.
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "hub/detector.h"
#include "hub/driver.h"
#include "hub/model.h"
#include "hub/radio.h"
#include "hub/store.h"

struct cJSON;

namespace hub {

using Clock = std::function<int64_t()>;  // ms dall'avvio

enum class PressStatus { Ok, NotFound, Busy, Error };

// Notifica "pulsante premuto" (dal telecomando fisico o via rete). Servirà per Matter/sincronizzazione.
using PressListener = std::function<void(const Remote &, const Button &, const std::string &source)>;

class Hub {
 public:
  Hub(IRadio &radio, IKeyValueStore &store, Clock clock);
  ~Hub();

  void begin();  // carica la configurazione
  void process_adv(const AdvPacket &p);
  void tick();   // ~ogni 100 ms

  // ---- rilevati
  std::string detected_json(bool all);
  void clear_detected();

  // ---- telecomandi / pulsanti (i metodi ritornano false / 0 e riempiono err in caso di errore)
  std::string remotes_json(bool full);
  std::string remote_json(int id);
  int create_remote_from_detected(const std::string &key, const std::string &name, std::string &err);
  int create_remote(const cJSON *body, std::string &err);
  bool update_remote(int id, const cJSON *body, std::string &err);
  bool delete_remote(int id);
  bool reorder_remotes(const std::vector<int> &ids);
  int add_button(int rid, const cJSON *body, std::string &err);
  bool update_button(int rid, int bid, const cJSON *body, std::string &err);
  bool delete_button(int rid, int bid);
  bool reorder_buttons(int rid, const std::vector<int> &ids);

  // ---- fanlamp
  int create_virtual_fanlamp(const std::string &name, const std::string &variant, int index, std::string &err);
  std::string fanlamp_info_json(int rid);  // varianti disponibili + comandi predefiniti per il telecomando

  // ---- diagnostica: registra tutte le raffiche di una sorgente (chiave dei rilevati)
  void diag_watch(const std::string &key);
  std::string diag_json();
  // Trasmissione di prova di un pacchetto arbitrario: {adv, remote_id?|address+addr_type, clone, duration, interval, repeats, gap}
  PressStatus diag_send(const cJSON *body, std::string &err);

  // ---- backup
  std::string export_json();
  bool import_json(const cJSON *body, bool replace, std::string &err, int *count);
  void factory_reset();

  // ---- apprendimento
  bool learn_start(int rid, int bid, const std::string &name, std::string &err);
  std::string learn_status_json();
  void learn_cancel();

  // ---- trasmissione
  PressStatus press(int rid, int bid, const std::string &source, std::string &err);

  // Pressione per nome (API /api/press): ignora maiuscole/accenti, accetta lo slug e una parte
  // del nome se univoca ("salotto" -> "Telecomando salotto").
  struct PressByName {
    PressStatus status = PressStatus::NotFound;
    std::string error;
    std::string remote, button;           // nomi risolti
    std::vector<std::string> candidates;  // nomi validi (in caso di 404)
    bool remote_found = false;
  };
  PressByName press_by_name(const std::string &remote, const std::string &button, const std::string &source);
  void add_press_listener(PressListener l);
  bool has_button(int rid, int bid);
  bool radio_busy() const { return radio_.busy(); }

  int64_t now() const { return clock_(); }

 private:
  struct Learn {
    enum Phase { Idle, Waiting, Capturing, Done, Timeout, Failed } phase = Idle;
    int rid = 0, bid = 0, result_bid = 0;
    std::string name, msg;
    int64_t start_ms = 0, prev_ms = 0;
    Capture cap;
    uint32_t seq = 0;
  };

  ProtocolDriver *driver(const std::string &protocol);
  Remote *find(int id);
  bool name_taken(const std::string &slug, int except_id);
  void finish_learn();
  void record_press(Remote &r, Button &b, const std::string &source);
  void save_remote(const Remote &r);
  void save_meta();
  void save_last();
  void load_last();

  IRadio &radio_;
  IKeyValueStore &store_;
  Clock clock_;
  std::recursive_mutex mtx_;
  std::vector<std::unique_ptr<ProtocolDriver>> drivers_;
  std::vector<Remote> remotes_;
  int next_id_ = 1;
  Detector detector_;
  Learn learn_;
  std::vector<PressListener> listeners_;
  struct DiagBurst {
    int64_t t_ms = 0, last_ms = 0;
    uint32_t packets = 0;
    int8_t rssi = 0;
    std::vector<proto::Bytes> frames;
    std::string decoded;
  };
  std::string diag_key_;
  std::vector<DiagBurst> diag_;
  bool last_dirty_ = false;
  int64_t last_saved_ms_ = 0;
  uint32_t adv_count_ = 0;
};

const char *press_status_text(PressStatus s);

}  // namespace hub
