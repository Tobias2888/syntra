#pragma once

#include "ui/Scale.h"

#include <vector>

namespace syntra
{
struct SpelledKey
{
    juce::String step;
    int alter = 0;
    int octave = 4;
};

int getKeySignature (const Scale& scale);
int findKeySignature (const std::vector<int>& keys, const std::vector<int>& suggestions);
int getKeyAlter (const juce::String& step, int fifths);
SpelledKey spellKey (int key, int fifths);
SpelledKey spellKey (int key, int fifths, int alter);
int getNaturalKey (int diatonic);
int getDiatonic (const SpelledKey& key);
int getKeyAlter (int diatonic, int fifths);
} // namespace syntra
