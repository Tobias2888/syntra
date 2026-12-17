#pragma once

#include "model/Model.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
bool isCover (const juce::ValueTree& node);
bool hasCover (Project& project);
juce::MemoryBlock createCoverData (const juce::File& imageFile);
bool setCover (Project& project, const juce::File& imageFile, juce::UndoManager* undo);
void removeCover (Project& project, juce::UndoManager* undo);
juce::Image loadCover (Project& project);

struct ProjectPreview
{
    bool exists = false;
    juce::Time modified;
    juce::Image cover;
};

ProjectPreview loadProjectPreview (const juce::File& file, const ProjectPreview& known);
void drawCover (juce::Graphics& g, juce::Rectangle<float> area, const juce::Image& cover, const juce::String& name, float corner);
void drawCover (juce::Graphics& g, juce::Rectangle<float> area, const juce::Image& cover, juce::Colour colour, float corner);
} // namespace syntra
