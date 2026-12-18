#pragma once

#include "types.h"

class SettingsStore {
 public:
  bool load(Settings* out);
  // Grava. Chamar só quando algo mudou (a flash tem ciclos de escrita limitados).
  bool save(const Settings& s);

  bool loadRemote(RemoteConfig* out);
  bool saveRemote(const RemoteConfig& c);
};
