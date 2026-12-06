#include "Paths.h"

#if JUCE_LINUX
#include <unistd.h>
#endif

namespace DillonBastanUpdater
{
juce::File serviceDataDirectory()
{
#if JUCE_MAC
	return juce::File("/Library/Application Support/Dillon Bastan/Plugin Updater");
#elif JUCE_WINDOWS
	const auto root = juce::SystemStats::getEnvironmentVariable("ProgramData", "C:\\ProgramData");
	return juce::File(root).getChildFile("Dillon Bastan").getChildFile("Plugin Updater");
#else
	if (::geteuid() == 0) return juce::File("/var/lib/dillon-bastan-plugin-updater");
	const auto state = juce::SystemStats::getEnvironmentVariable("XDG_STATE_HOME", {});
	const auto root = state.isNotEmpty()
	                      ? juce::File(state)
	                      : juce::File::getSpecialLocation(juce::File::userHomeDirectory)
	                            .getChildFile(".local/state");
	return root.getChildFile("dillon-bastan-plugin-updater");
#endif
}

juce::File serviceStateFile()
{
	return serviceDataDirectory().getChildFile("state.json");
}

juce::File serviceStagingDirectory()
{
	return serviceDataDirectory().getChildFile("staging");
}

juce::String serviceName()
{
	return "com.dillonbastan.plugin-updater";
}

juce::String socketPath(bool user)
{
#if JUCE_LINUX
	if (user)
	{
		const auto runtime = juce::SystemStats::getEnvironmentVariable("XDG_RUNTIME_DIR", {});
		if (runtime.isNotEmpty())
			return juce::File(runtime)
			    .getChildFile("dillon-bastan-plugin-updater.sock")
			    .getFullPathName();
		return {};
	}
	return "/run/dillon-bastan-plugin-updater.sock";
#else
	juce::ignoreUnused(user);
	return {};
#endif
}
}  // namespace DillonBastanUpdater
