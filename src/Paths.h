#pragma once

#include <juce_core/juce_core.h>

namespace DillonBastanUpdater
{
juce::File serviceDataDirectory();
juce::File serviceStateFile();
juce::File serviceStagingDirectory();
juce::String serviceName();
juce::String socketPath(bool user);
}  // namespace DillonBastanUpdater
