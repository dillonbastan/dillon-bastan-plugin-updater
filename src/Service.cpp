#include "Service.h"

#include <algorithm>

#include "Manifest.h"
#include "Paths.h"
#include "Products.h"

namespace DillonBastanUpdater
{
namespace
{
constexpr auto quietPeriodMs = 5000;
constexpr auto storageLimit = 1024ll * 1024ll * 1024ll;
constexpr auto versionCharacters =
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.-+";

juce::String extensionFor(const Asset& asset)
{
	if (asset.type == "pkg") return ".pkg";
	if (asset.type == "nsis") return ".exe";
	return ".tar.gz";
}

bool validInstallerVersion(const juce::String& version)
{
	const auto number = version.startsWithChar('v') ? version.substring(1) : version;
	return number.isNotEmpty() && juce::CharacterFunctions::isDigit(number[0]) &&
	       number.length() <= 64 &&
	       number.containsOnly(versionCharacters);
}

bool isNewer(juce::String candidate, juce::String current)
{
	auto parse = [](juce::String version)
	{
		if (version.startsWithChar('v')) version = version.substring(1);
		juce::Array<int> result;
		for (const auto& token : juce::StringArray::fromTokens(
		         version.upToFirstOccurrenceOf("-", false, false), ".", {}))
			result.add(token.getIntValue());
		return result;
	};
	const auto left = parse(candidate);
	const auto right = parse(current);
	for (int i = 0; i < juce::jmax(left.size(), right.size()); ++i)
	{
		const int a = i < left.size() ? left[i] : 0;
		const int b = i < right.size() ? right[i] : 0;
		if (a != b) return a > b;
	}
	return false;
}
}

Service::Service() :
    Thread("Dillon Bastan Plugin Updater")
{
	serviceDataDirectory().createDirectory();
	serviceStagingDirectory().createDirectory();
	m_state.load();
	cleanup();
	removeDeadHosts();
	m_state.save();
	startThread();
}

Service::~Service()
{
	signalThreadShouldExit();
	stopThread(5000);
}

juce::MemoryBlock Service::handle(const void* data, size_t size, ProcessIdentity peer)
{
	Request request;
	if (!decode(data, size, request) || peer.process == 0 || peer.token == 0)
		return encode(Response{false, 0, {}, "Invalid request."});
	Response response;
	switch (request.command)
	{
		case Command::registerHost:
			response = registerHost(request, peer);
			break;
		case Command::submit:
			response = submit(request, peer);
			break;
		case Command::status:
			response = status(request);
			break;
	}
	return encode(response);
}

void Service::run()
{
	int cleanupTicks = 0;
	while (!threadShouldExit())
	{
		{
			const juce::ScopedLock lock(m_lock);
			if (removeDeadHosts()) m_state.save();
			if (++cleanupTicks >= 120)
			{
				cleanup();
				cleanupTicks = 0;
			}
		}
		stageSubmittedJobs();
		installReadyJobs();
		wait(500);
	}
}

Response Service::registerHost(const Request& request, ProcessIdentity peer)
{
	const juce::ScopedLock lock(m_lock);
	if (m_state.addHost({request.product, peer.process, peer.token})) m_state.save();
	if (const auto* job = m_state.find(request.product))
		return {true, job->state, job->version, job->message};
	return {true, 1, {}, {}};
}

Response Service::submit(const Request& request, ProcessIdentity peer)
{
	const auto source = juce::File(request.path);
	Job job;
	if (const auto verified = readJob(source, job, false); verified.failed())
		return {false, 0, {}, verified.getErrorMessage()};
	if (job.manifest.product != request.product) return {false, 0, {}, "Product mismatch."};

	const juce::ScopedLock lock(m_lock);
	const bool added = m_state.addHost({request.product, peer.process, peer.token});
	if (const auto* existing = m_state.find(request.product);
	    existing != nullptr && existing->version == job.manifest.version &&
	    existing->sha256 == job.manifest.asset.sha256 && existing->state >= 2 &&
	    existing->state <= 5)
	{
		if (added) m_state.save();
		return {true, existing->state, existing->version, existing->message};
	}

	auto installed = m_state.installedVersion(request.product);
	const auto registered = serviceDataDirectory()
	                            .getChildFile("products")
	                            .getChildFile(request.product + ".version")
	                            .loadFileAsString()
	                            .trim();
	const bool newerRegistration = installed.isEmpty() || isNewer(registered, installed);
	if (registered.isEmpty())
	{
		if (added) m_state.save();
		return {false, 0, {}, "The product is not registered."};
	}
	if (newerRegistration && registered.isNotEmpty())
	{
		installed = registered;
		m_state.setInstalledVersion(request.product, registered);
	}
	if (installed.isEmpty())
	{
		if (added) m_state.save();
		return {false, 0, {}, "The product is not registered."};
	}
	if (!isNewer(job.manifest.version, installed))
	{
		if (added || newerRegistration) m_state.save();
		return {false, 0, {}, "The update is not newer than the installed version."};
	}

	m_state.put({request.product,
	             job.manifest.version,
	             job.installer.getFullPathName(),
	             job.manifest.asset.sha256,
	             job.manifest.envelope,
	             {},
	             2,
	             juce::Time::currentTimeMillis()});
	m_state.save();
	return {true, 2, job.manifest.version, {}};
}

Response Service::status(const Request& request)
{
	const juce::ScopedLock lock(m_lock);
	if (const auto* job = m_state.find(request.product))
		return {true, job->state, job->version, job->message};
	return {true, 1, {}, {}};
}

bool Service::removeDeadHosts()
{
	std::vector<HostStateData> dead;
	for (const auto& host : m_state.hosts())
		if (!processAlive({host.process, host.token})) dead.push_back(host);
	for (const auto& host : dead)
	{
		m_state.removeHost(host.process, host.token);
		if (!hasActiveHost(host.product))
			if (auto* job = m_state.find(host.product); job != nullptr && job->state == 3)
				job->updated = juce::Time::currentTimeMillis();
	}
	return !dead.empty();
}

void Service::stageSubmittedJobs()
{
	JobStateData stored;
	{
		const juce::ScopedLock lock(m_lock);
		for (const auto& candidate : m_state.jobs())
			if (candidate.state == 2)
			{
				stored = candidate;
				break;
			}
	}
	if (stored.product.isEmpty()) return;

	auto fail = [&](const juce::String& message)
	{
		const juce::ScopedLock lock(m_lock);
		if (auto* job = m_state.find(stored.product);
		    job != nullptr && job->version == stored.version && job->state == 2)
		{
			job->state = 6;
			job->message = message.substring(0, 512);
			job->updated = juce::Time::currentTimeMillis();
			m_state.save();
		}
	};

	const auto* product = findProduct(stored.product);
	if (product == nullptr)
	{
		fail("Unknown product.");
		return;
	}
	Manifest manifest;
	if (const auto result = verifyManifest(stored.envelope, *product, manifest); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}
	const auto destination = serviceStagingDirectory().getChildFile(
	    stored.product + "-" + stored.version + extensionFor(manifest.asset));
	const auto temporary = destination.getSiblingFile(destination.getFileName() + "." +
	                                                  juce::Uuid().toString() + ".part");
	const juce::ScopeGuard removeTemporary{[&] { temporary.deleteFile(); }};
	if (!juce::File(stored.installer).copyFileTo(temporary))
	{
		fail("Could not stage the update.");
		return;
	}
	if (const auto result = verifyInstaller(temporary, manifest.asset); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}
	if (const auto result = verifyPlatformInstaller(temporary, *product); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}

	const juce::ScopedLock lock(m_lock);
	auto* job = m_state.find(stored.product);
	if (job == nullptr || job->version != stored.version || job->state != 2) return;
	destination.deleteFile();
	if (!temporary.moveFileTo(destination))
	{
		job->state = 6;
		job->message = "Could not commit the staged update.";
		job->updated = juce::Time::currentTimeMillis();
		m_state.save();
		return;
	}
	job->installer = destination.getFullPathName();
	job->state = 3;
	job->message.clear();
	job->updated = juce::Time::currentTimeMillis();
	m_state.save();
}

void Service::installReadyJobs()
{
	const auto now = juce::Time::currentTimeMillis();
	JobStateData stored;
	bool ready = false;
	{
		const juce::ScopedLock lock(m_lock);
		bool changed = false;
		for (const auto& candidate : m_state.jobs())
		{
			if (candidate.state >= 2 && candidate.state <= 4 &&
			    !serviceDataDirectory()
			         .getChildFile("products")
			         .getChildFile(candidate.product + ".version")
			         .existsAsFile())
			{
				if (auto* job = m_state.find(candidate.product))
				{
					job->state = 6;
					job->message = "The product is no longer installed.";
					changed = true;
				}
				continue;
			}
			if (candidate.state != 3 || hasActiveHost(candidate.product) ||
			    now - candidate.updated < quietPeriodMs)
				continue;
			if (auto* job = m_state.find(candidate.product))
			{
				stored = *job;
				ready = true;
			}
			break;
		}
		if (changed) m_state.save();
	}
	if (!ready) return;

	auto fail = [&](const juce::String& message)
	{
		const juce::ScopedLock lock(m_lock);
		if (auto* job = m_state.find(stored.product);
		    job != nullptr && job->version == stored.version && job->state == 3)
		{
			job->state = 6;
			job->message = message.substring(0, 512);
			job->updated = juce::Time::currentTimeMillis();
			m_state.save();
		}
	};

	const auto* product = findProduct(stored.product);
	if (product == nullptr)
	{
		fail("Unknown product.");
		return;
	}
	Manifest manifest;
	if (const auto result = verifyManifest(stored.envelope, *product, manifest); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}
	Job job{manifest, juce::File(stored.installer), {}};
	if (const auto result = verifyInstaller(job.installer, manifest.asset); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}
	if (const auto result = verifyPlatformInstaller(job.installer, *product); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}

	if (const auto result = preparePlatformPackage(job.installer); result.failed())
	{
		fail(result.getErrorMessage());
		return;
	}
	const juce::ScopedLock lock(m_lock);
	auto* jobState = m_state.find(stored.product);
	if (jobState == nullptr || jobState->version != stored.version || jobState->state != 3) return;
	if (hasActiveHost(stored.product))
	{
		jobState->state = 3;
		jobState->updated = juce::Time::currentTimeMillis();
		m_state.save();
		return;
	}
	jobState->state = 4;
	jobState->updated = juce::Time::currentTimeMillis();
	m_state.save();
	const auto installed = installPlatformPackage(job.installer, job);
	if (installed.wasOk())
	{
		if (!platformInstallIsAsynchronous())
		{
			jobState->state = 5;
			jobState->message.clear();
			jobState->updated = juce::Time::currentTimeMillis();
			m_state.setInstalledVersion(jobState->product, jobState->version);
			job.installer.deleteFile();
		}
	}
	else
	{
		jobState->state = 6;
		jobState->message = installed.getErrorMessage().substring(0, 512);
		jobState->updated = juce::Time::currentTimeMillis();
	}
	m_state.save();
}

bool Service::hasActiveHost(const juce::String& product) const
{
	for (const auto& host : m_state.hosts())
		if (host.product == product) return true;
	return false;
}

void Service::reconcileInstalledJobs()
{
	bool changed = false;
	const auto now = juce::Time::currentTimeMillis();
	for (const auto& stored : m_state.jobs())
	{
		const auto registered = serviceDataDirectory()
		                            .getChildFile("products")
		                            .getChildFile(stored.product + ".version")
		                            .loadFileAsString()
		                            .trim();
		if (validInstallerVersion(registered) &&
		    m_state.installedVersion(stored.product) != registered)
		{
			m_state.setInstalledVersion(stored.product, registered);
			changed = true;
		}
		if (stored.state == 4 && now - stored.updated < 5ll * 60ll * 1000ll) continue;
		if (validInstallerVersion(registered) && validInstallerVersion(stored.version) &&
		    (registered == stored.version || isNewer(registered, stored.version)))
		{
			if (stored.state == 5) continue;
			auto* job = m_state.find(stored.product);
			job->state = 5;
			job->message.clear();
			job->updated = now;
			changed = true;
		}
		else if (stored.state == 4)
		{
			auto* job = m_state.find(stored.product);
			job->state = 6;
			job->message =
			    "The installer did not confirm completion. Please install "
			    "the update manually.";
			job->updated = now;
			changed = true;
		}
	}
	if (changed) m_state.save();
}

void Service::cleanup()
{
	reconcileInstalledJobs();
	juce::Array<juce::File> registrations;
	serviceDataDirectory()
	    .getChildFile("products")
	    .findChildFiles(registrations, juce::File::findFiles, false, "*.version");
	auto obsolete = [&](juce::String name)
	{
		if (name.startsWith("extract-")) name = name.substring(8);
		if (name.endsWith(".pkg") || name.endsWith(".exe"))
			name = name.dropLastCharacters(4);
		else if (name.endsWith(".tar.gz"))
			name = name.dropLastCharacters(7);
		else
			return false;
		for (const auto& registration : registrations)
		{
			const auto product = registration.getFileNameWithoutExtension();
			if (findProduct(product) == nullptr || !name.startsWith(product + "-")) continue;
			const auto version = name.substring(product.length() + 1);
			const auto installed = registration.loadFileAsString().trim();
			return validInstallerVersion(version) && validInstallerVersion(installed) &&
			       (version == installed || isNewer(installed, version));
		}
		return false;
	};

	juce::Array<juce::File> files;
	serviceStagingDirectory().findChildFiles(files, juce::File::findFilesAndDirectories, false);
	std::sort(files.begin(), files.end(), [](const auto& a, const auto& b)
	          { return a.getLastModificationTime() < b.getLastModificationTime(); });
	juce::int64 total = 0;
	for (const auto& file : files)
		if (!file.isDirectory() && !file.isSymbolicLink()) total += file.getSize();
	const auto now = juce::Time::currentTimeMillis();
	for (const auto& file : files)
	{
		if (file.isSymbolicLink()) continue;
		const auto name = file.getFileName();
		bool active = name.endsWith(".part") &&
		              file.getLastModificationTime().toMilliseconds() >= now - 60ll * 60ll * 1000ll;
		for (const auto& job : m_state.jobs())
			if (job.state >= 2 && job.state <= 4 &&
			    (juce::File(job.installer) == file ||
			     name == "extract-" + juce::File(job.installer).getFileName()))
				active = true;
		if (active) continue;
		if (file.isDirectory())
		{
			if (name.startsWith("extract-") &&
			    (obsolete(name) || file.getLastModificationTime().toMilliseconds() <
			                           now - 24ll * 60ll * 60ll * 1000ll))
				file.deleteRecursively();
		}
		else if (obsolete(name) || total > storageLimit)
		{
			const auto size = file.getSize();
			if (file.deleteFile()) total -= size;
		}
	}
}

Service& service()
{
	static Service instance;
	return instance;
}
}
