#pragma once

#include <juce_core/juce_core.h>

#include "Manifest.h"
#include "Products.h"

namespace DillonBastanUpdater
{
struct ProcessIdentity
{
	uint64_t process{0};
	uint64_t token{0};
};

bool processAlive(const ProcessIdentity& process);
juce::Result preparePlatformPackage(const juce::File& installer);
juce::Result verifyPlatformInstaller(const juce::File& installer, const Product& product);
juce::Result installPlatformPackage(const juce::File& installer, const Job& job);
bool platformInstallIsAsynchronous() noexcept;
int runService();
}  // namespace DillonBastanUpdater
