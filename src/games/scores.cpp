#include "scores.h"

#include <Preferences.h>

namespace {
const char* key(GameScore game) { return game == GameScore::ORBIT ? "orbit" : "catch"; }
}

uint16_t gameBest(GameScore game) {
  Preferences prefs;
  if (!prefs.begin("games", true)) return 0;
  const uint16_t best = prefs.getUShort(key(game), 0);
  prefs.end();
  return best;
}

bool gameBestSave(GameScore game, uint16_t score) {
  if (score <= gameBest(game)) return false;
  Preferences prefs;
  if (!prefs.begin("games", false)) return false;
  prefs.putUShort(key(game), score);
  prefs.end();
  return true;
}
