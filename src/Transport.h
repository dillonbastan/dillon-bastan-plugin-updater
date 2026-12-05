#pragma once

#include <juce_core/juce_core.h>

namespace DillonBastanUpdater
{
bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response);
bool enableService();
}  // namespace DillonBastanUpdater
