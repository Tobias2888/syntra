#pragma once

#include "engine/ProcessorRegistry.h"
#include "instruments/SampledInstrument.h"
#include "ui/DemoProject.h"

inline std::unique_ptr<syntra::Project> createSheetProject()
{
    std::unique_ptr<syntra::Project> project = syntra::createEmptyProject();
    const juce::String type = syntra::makeBuiltinProcessorType (syntra::SampledInstrument::kTypeId);
    syntra::Channel piano = project->addChannel ("Piano", type, nullptr);
    piano.setProcessorState (syntra::SampledInstrument::createState (0, 0), nullptr);

    syntra::Pattern pattern = project->getCurrentPattern();
    pattern.setSheetMusic (true, nullptr);
    pattern.setLengthTicks (syntra::kPpq * 4 * 8, nullptr);
    pattern.getNoteList (piano.getId(), true, nullptr);
    project->setSelectedChannel (piano.getId());
    return project;
}
