#pragma once

#include <juce_core/juce_core.h>

namespace DillonBastanUpdater
{
enum class JobState : uint8_t
{
	unavailable,
	idle,
	verifying,
	waiting,
	installing,
	installed,
	failed
};

struct Status
{
	JobState state{JobState::unavailable};
	juce::String version;
	juce::String message;
};

class Client
{
   public:
	explicit Client(juce::String product);
	~Client();

	bool registerHost();
	Status registerHostAndGetStatus();
	bool submit(const juce::File& job);
	Status getStatus();
	bool isAvailable();
	bool requestEnable();

   private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
}  // namespace DillonBastanUpdater
