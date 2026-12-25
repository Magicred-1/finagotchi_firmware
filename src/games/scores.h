// scores.h — best score of each solo game, kept on the device.
#pragma once

#include <stdint.h>

enum class GameScore : uint8_t { ORBIT = 0, CATCH = 1 };

uint16_t gameBest(GameScore game);
bool gameBestSave(GameScore game, uint16_t score);   // true if it is a new best
