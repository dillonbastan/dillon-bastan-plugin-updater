#pragma once

#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>

#include "Products.h"

namespace DillonBastanUpdater
{
struct Asset
{
	juce::String url;
	juce::String sha256;
	juce::String type;
	juce::int64 size{0};
};

struct Manifest
{
	juce::String product;
	juce::String version;
	juce::String envelope;
	Asset asset;
};

struct Job
{
	Manifest manifest;
	juce::File installer;
	juce::File source;
};

juce::Result verifyManifest(const juce::String& envelope, const Product& product,
	                        Manifest& result);
juce::Result readJob(const juce::File& file, Job& result, bool verifyFile = true);
juce::Result verifyInstaller(const juce::File& file, const Asset& asset);
}  // namespace DillonBastanUpdater
