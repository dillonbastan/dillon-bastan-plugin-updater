#pragma once

#include <juce_core/juce_core.h>

namespace DillonBastanUpdater
{
struct JobStateData
{
	juce::String product;
	juce::String version;
	juce::String installer;
	juce::String sha256;
	juce::String envelope;
	juce::String message;
	int state{0};
	juce::int64 updated{0};
};

struct HostStateData
{
	juce::String product;
	uint64_t process{0};
	uint64_t token{0};
};

struct ProductStateData
{
	juce::String product;
	juce::String installedVersion;
};

class StateStore
{
   public:
	bool load();
	bool save() const;
	JobStateData* find(const juce::String& product);
	const JobStateData* find(const juce::String& product) const;
	JobStateData& put(JobStateData job);
	bool addHost(HostStateData host);
	void removeHost(uint64_t process, uint64_t token);
	void setInstalledVersion(const juce::String& product, const juce::String& version);
	juce::String installedVersion(const juce::String& product) const;
	const std::vector<JobStateData>& jobs() const noexcept { return m_jobs; }
	const std::vector<HostStateData>& hosts() const noexcept { return m_hosts; }

   private:
	std::vector<JobStateData> m_jobs;
	std::vector<HostStateData> m_hosts;
	std::vector<ProductStateData> m_products;
};
}  // namespace DillonBastanUpdater
