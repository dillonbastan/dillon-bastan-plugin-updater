#include "Service.h"

#include "Manifest.h"
#include "Paths.h"
#include "Products.h"

#include <algorithm>

namespace DillonBastanUpdater
{
namespace
{
constexpr auto quietPeriodMs = 5000;
constexpr auto storageLimit = 1024ll * 1024ll * 1024ll;

juce::String extensionFor(const Asset& asset)
{
	if (asset.type == "pkg") return ".pkg";
	if (asset.type == "nsis") return ".exe";
	return ".tar.gz";
}

bool isNewer(juce::String candidate, juce::String current)
{
	auto parse = [](juce::String version)
	{
		if (version.startsWithChar('v')) version = version.substring(1);
		juce::Array<int> result;
		for (const auto& token : juce::StringArray::fromTokens(version.upToFirstOccurrenceOf(
		                                                     "-", false, false), ".", {}))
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
}  // namespace

Service::Service() : Thread("Dillon Bastan Plugin Updater")
{
	serviceDataDirectory().createDirectory();
	serviceStagingDirectory().createDirectory();
	m_state.load();
	for (const auto& stored : m_state.jobs())
	{
		if (stored.state != 4) continue;
		auto* job = m_state.find(stored.product);
		if (job == nullptr) continue;
		const auto installed = serviceDataDirectory()
		                           .getChildFile("products")
		                           .getChildFile(stored.product + ".version")
		                           .loadFileAsString()
		                           .trim();
		if (installed == stored.version)
		{
			job->state = 5;
			job->message.clear();
			m_state.setInstalledVersion(stored.product, stored.version);
			juce::File(stored.installer).deleteFile();
		}
		else
		{
			job->state = 3;
			job->updated = juce::Time::currentTimeMillis();
		}
	}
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
	while (!threadShouldExit())
	{
		{
			const juce::ScopedLock lock(m_lock);
			removeDeadHosts();
			installReadyJobs();
			cleanup();
			m_state.save();
		}
		wait(500);
	}
}

Response Service::registerHost(const Request& request, ProcessIdentity peer)
{
	const juce::ScopedLock lock(m_lock);
	m_state.addHost({request.product, peer.process, peer.token});
	m_state.save();
	return {true, 0, {}, {}};
}

Response Service::submit(const Request& request, ProcessIdentity peer)
{
	const auto source = juce::File(request.path);
	Job job;
	if (const auto verified = readJob(source, job); verified.failed())
		return {false, 0, {}, verified.getErrorMessage()};
	if (job.manifest.product != request.product)
		return {false, 0, {}, "Product mismatch."};
	const auto* product = findProduct(request.product);
	if (product == nullptr) return {false, 0, {}, "Unknown product."};
	if (const auto verified = verifyPlatformInstaller(job.installer, *product); verified.failed())
		return {false, 0, {}, verified.getErrorMessage()};

	const juce::ScopedLock lock(m_lock);
	m_state.addHost({request.product, peer.process, peer.token});
	if (const auto* existing = m_state.find(request.product);
	    existing != nullptr && existing->version == job.manifest.version &&
	    existing->sha256 == job.manifest.asset.sha256 && existing->state >= 3 &&
	    existing->state <= 5)
		return {true, existing->state, existing->version, existing->message};
	auto installed = m_state.installedVersion(request.product);
	if (installed.isEmpty())
		installed = serviceDataDirectory()
		                .getChildFile("products")
		                .getChildFile(request.product + ".version")
		                .loadFileAsString()
		                .trim();
	if (installed.isEmpty()) return {false, 0, {}, "The product is not registered."};
	if (!isNewer(job.manifest.version, installed))
		return {false, 0, {}, "The update is not newer than the installed version."};

	const auto destination = serviceStagingDirectory().getChildFile(
	    request.product + "-" + job.manifest.version + extensionFor(job.manifest.asset));
	const auto temporary = destination.getSiblingFile(destination.getFileName() + ".part");
	temporary.deleteFile();
	if (!job.installer.copyFileTo(temporary))
		return {false, 0, {}, "Could not stage the update."};
	if (const auto verified = verifyInstaller(temporary, job.manifest.asset); verified.failed())
	{
		temporary.deleteFile();
		return {false, 0, {}, verified.getErrorMessage()};
	}
	if (const auto verified = verifyPlatformInstaller(temporary, *product); verified.failed())
	{
		temporary.deleteFile();
		return {false, 0, {}, verified.getErrorMessage()};
	}
	destination.deleteFile();
	if (!temporary.moveFileTo(destination))
	{
		temporary.deleteFile();
		return {false, 0, {}, "Could not commit the staged update."};
	}

	const auto now = juce::Time::currentTimeMillis();
	m_state.put({request.product, job.manifest.version, destination.getFullPathName(),
	             job.manifest.asset.sha256, job.manifest.envelope, {}, 3, now});
	m_state.save();
	return {true, 3, job.manifest.version, {}};
}

Response Service::status(const Request& request)
{
	const juce::ScopedLock lock(m_lock);
	if (const auto* job = m_state.find(request.product))
		return {true, job->state, job->version, job->message};
	return {true, 1, {}, {}};
}

void Service::removeDeadHosts()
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
}

void Service::installReadyJobs()
{
	const auto now = juce::Time::currentTimeMillis();
	for (const auto& stored : m_state.jobs())
	{
		if (stored.state == 4 && now - stored.updated >= 10 * 60 * 1000)
		{
			if (auto* job = m_state.find(stored.product))
			{
				const auto installed = serviceDataDirectory()
				                           .getChildFile("products")
				                           .getChildFile(stored.product + ".version")
				                           .loadFileAsString()
				                           .trim();
				if (installed == stored.version)
				{
					job->state = 5;
					job->message.clear();
					m_state.setInstalledVersion(stored.product, stored.version);
					juce::File(stored.installer).deleteFile();
				}
				else
				{
					job->state = 3;
					job->updated = now;
				}
			}
			continue;
		}
		if (stored.state != 3 || hasActiveHost(stored.product) ||
		    now - stored.updated < quietPeriodMs)
			continue;
		auto* jobState = m_state.find(stored.product);
		if (jobState == nullptr) continue;
		const auto* product = findProduct(stored.product);
		if (product == nullptr) continue;
		Manifest manifest;
		if (const auto verified = verifyManifest(stored.envelope, *product, manifest);
		    verified.failed())
		{
			jobState->state = 6;
			jobState->message = verified.getErrorMessage();
			continue;
		}
		Job job{manifest, juce::File(stored.installer), {}};
		if (const auto verified = verifyInstaller(job.installer, manifest.asset); verified.failed())
		{
			jobState->state = 6;
			jobState->message = verified.getErrorMessage();
			continue;
		}
		if (const auto verified = verifyPlatformInstaller(job.installer, *product);
		    verified.failed())
		{
			jobState->state = 6;
			jobState->message = verified.getErrorMessage();
			continue;
		}
		jobState->state = 4;
		jobState->updated = now;
		m_state.save();
		const auto installed = installPlatformPackage(job.installer, job);
		if (installed.wasOk())
		{
			if (platformInstallIsAsynchronous()) continue;
			jobState->state = 5;
			jobState->message.clear();
			jobState->updated = juce::Time::currentTimeMillis();
			m_state.setInstalledVersion(jobState->product, jobState->version);
			job.installer.deleteFile();
		}
		else
		{
			jobState->state = 6;
			jobState->message = installed.getErrorMessage().substring(0, 512);
			jobState->updated = juce::Time::currentTimeMillis();
		}
	}
}

bool Service::hasActiveHost(const juce::String& product) const
{
	for (const auto& host : m_state.hosts())
		if (host.product == product) return true;
	return false;
}

void Service::cleanup()
{
	juce::Array<juce::File> files;
	serviceStagingDirectory().findChildFiles(files, juce::File::findFilesAndDirectories, false);
	std::sort(files.begin(), files.end(),
	          [](const auto& a, const auto& b)
	          { return a.getLastModificationTime() < b.getLastModificationTime(); });
	juce::int64 total = 0;
	for (const auto& file : files)
		if (!file.isDirectory()) total += file.getSize();
	for (const auto& file : files)
	{
		if (total <= storageLimit) break;
		bool active = false;
		for (const auto& job : m_state.jobs())
			if (juce::File(job.installer) == file && job.state >= 3 && job.state <= 4) active = true;
		if (!active && !file.isDirectory())
		{
			total -= file.getSize();
			file.deleteFile();
		}
	}
	const auto stale = juce::Time::currentTimeMillis() - 24ll * 60ll * 60ll * 1000ll;
	for (const auto& file : files)
		if (file.isDirectory() && file.getFileName().startsWith("extract-") &&
		    file.getLastModificationTime().toMilliseconds() < stale)
			file.deleteRecursively();
}

Service& service()
{
	static Service instance;
	return instance;
}
}  // namespace DillonBastanUpdater
