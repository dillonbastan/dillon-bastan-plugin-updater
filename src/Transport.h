#pragma once

#include <juce_core/juce_core.h>
#include "DillonBastanUpdater/Client.h"

namespace DillonBastanUpdater
{
bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response,
	          const juce::String& product);
bool enableService(const juce::String& product);
#if JUCE_MAC
EnableResult enableMacService(const juce::String& product);
#endif
}
