#pragma once

#include <juce_core/juce_core.h>

namespace DillonBastanUpdater
{
struct Product
{
	juce::String id;
	juce::String releasePrefix;
	juce::String macPackageSigner;
	juce::String windowsPublisher;
};

const Product* findProduct(const juce::String& id) noexcept;
}  // namespace DillonBastanUpdater
