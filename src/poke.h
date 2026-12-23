/*
  poke.h — what a run of pokes gets back. The lines and faces are the app's
  (features/pet/goofy.ts), so the pet answers the same way on both.
*/

#pragma once

#include "pet.h"

struct PokeAnswer {
  const char* line;
  PetFace face;
  PetReaction react;
};

// `count` is the pokes in a row (1-10), `turn` rotates lines and faces so the
// same poke never repeats twice in a row.
inline PokeAnswer pokeAnswer(uint8_t count, uint8_t turn) {
  static const char* const BOOP[] = { "Boop!", "That\xE2\x80\x99s my face.", "I felt that!",
                                      "Hi hi hi!", "Careful, I\xE2\x80\x99m squishy.", "Do it again." };
  static const char* const TICKLE[] = { "Hehehe, stop it!", "That tickles!", "Okay, okay, okay!" };
  static const char* const DIZZY[] = { "Whoa\xE2\x80\xA6 the room is spinning.", "I need to lie down.",
                                       "Too much boop." };
  static const char* const GRUMPY[] = { "Okay. THAT is enough.", "Do I look like a drum?",
                                        "I\xE2\x80\x99m telling on you." };
  static const PetFace BOOP_FACES[] = { PetFace::WOW, PetFace::WINK, PetFace::SHY,
                                        PetFace::DERP, PetFace::SUSPICIOUS };
  if (count >= 9) return { GRUMPY[turn % 3], PetFace::GRUMPY, PetReaction::REACT_SPIN };
  if (count >= 6) return { DIZZY[turn % 3], PetFace::DIZZY, PetReaction::REACT_SPIN };
  if (count >= 3) return { TICKLE[turn % 3], PetFace::GIGGLE, PetReaction::REACT_DANCE };
  return { BOOP[turn % 6], BOOP_FACES[turn % 5], PetReaction::REACT_JUMP };
}
