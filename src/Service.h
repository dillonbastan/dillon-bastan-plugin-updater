#pragma once

#include <juce_core/juce_core.h>

#include "Protocol.h"
#include "ServicePlatform.h"
#include "State.h"

namespace DillonBastanUpdater
{
class Service final : private juce::Thread
{
   public:
	Service();
	~Service() override;

	juce::MemoryBlock handle(const void* data, size_t size, ProcessIdentity peer);

   private:
	void run() override;
	Response registerHost(const Request& request, ProcessIdentity peer);
	Response submit(const Request& request, ProcessIdentity peer);
	Response status(const Request& request);
	bool removeDeadHosts();
	void stageSubmittedJobs();
	void installReadyJobs();
	bool hasActiveHost(const juce::String& product) const;
	void cleanup();

	mutable juce::CriticalSection m_lock;
	StateStore m_state;
};

Service& service();
}  // namespace DillonBastanUpdater
