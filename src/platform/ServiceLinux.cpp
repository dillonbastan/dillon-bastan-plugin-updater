#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "Paths.h"
#include "Service.h"

namespace DillonBastanUpdater
{
namespace
{
volatile std::sig_atomic_t stopping = 0;

uint64_t tokenForProcess(pid_t process)
{
	std::ifstream stream("/proc/" + std::to_string(process) + "/stat");
	std::string line;
	if (!std::getline(stream, line)) return 0;
	const auto close = line.rfind(')');
	if (close == std::string::npos || close + 2 >= line.size()) return 0;
	std::istringstream fields(line.substr(close + 2));
	std::string value;
	for (int field = 3; field <= 22; ++field)
	{
		if (!(fields >> value)) return 0;
		if (field == 22)
		{
			char* end = nullptr;
			errno = 0;
			const auto token = std::strtoull(value.c_str(), &end, 10);
			return errno == 0 && end != value.c_str() && *end == '\0' ? token : 0;
		}
	}
	return 0;
}

bool transfer(int socket, void* data, size_t size, bool write)
{
	auto* bytes = static_cast<uint8_t*>(data);
	while (size > 0)
	{
		const auto result =
		    write ? ::send(socket, bytes, size, MSG_NOSIGNAL) : ::recv(socket, bytes, size, 0);
		if (result <= 0) return false;
		bytes += result;
		size -= (size_t)result;
	}
	return true;
}

void signalHandler(int)
{
	stopping = 1;
}

juce::File findInstallScript(const juce::File& root)
{
	juce::Array<juce::File> scripts;
	root.findChildFiles(scripts, juce::File::findFiles, true, "install.sh");
	return scripts.size() == 1 ? scripts[0] : juce::File{};
}
}  // namespace

bool processAlive(const ProcessIdentity& process)
{
	return process.process > 0 && ::kill((pid_t)process.process, 0) == 0 &&
	       tokenForProcess((pid_t)process.process) == process.token;
}

juce::Result verifyPlatformInstaller(const juce::File&, const Product&)
{
	return juce::Result::ok();
}

juce::Result preparePlatformPackage(const juce::File& installer)
{
	const auto extraction =
	    serviceStagingDirectory().getChildFile("extract-" + installer.getFileName());
	if (extraction.exists()) extraction.deleteRecursively();
	if (extraction.createDirectory().failed())
		return juce::Result::fail("Could not stage the Linux update.");
	juce::ChildProcess tar;
	if (!tar.start(
	        {"/bin/tar", "-xzf", installer.getFullPathName(), "-C", extraction.getFullPathName()}))
		return juce::Result::fail("Could not extract the Linux update.");
	tar.readAllProcessOutput();
	if (!tar.waitForProcessToFinish(-1) || tar.getExitCode() != 0)
		return juce::Result::fail("Could not extract the Linux update.");
	const auto script = findInstallScript(extraction);
	if (!script.existsAsFile()) return juce::Result::fail("Invalid Linux update.");
	return juce::Result::ok();
}

juce::Result installPlatformPackage(const juce::File& installer, const Job&)
{
	const auto script = findInstallScript(
	    serviceStagingDirectory().getChildFile("extract-" + installer.getFileName()));
	if (!script.existsAsFile()) return juce::Result::fail("Invalid Linux update.");
	juce::ChildProcess install;
	const auto mode = ::geteuid() == 0 ? "system-root" : "user-update";
	if (!install.start({"/bin/bash", script.getFullPathName(), mode}, 0))
		return juce::Result::fail("Could not start the Linux installer.");
	return juce::Result::ok();
}

bool platformInstallIsAsynchronous() noexcept
{
	return true;
}

int runService()
{
	std::signal(SIGINT, signalHandler);
	std::signal(SIGTERM, signalHandler);
	service();
	const auto path = socketPath(::geteuid() != 0);
	if (path.isEmpty() || path.getNumBytesAsUTF8() >= sizeof(sockaddr_un::sun_path)) return 1;
	juce::File(path).deleteFile();
	const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (listener < 0) return 1;
	const juce::ScopeGuard close{[&]
	                             {
		                             ::close(listener);
		                             juce::File(path).deleteFile();
	                             }};
	sockaddr_un address{};
	address.sun_family = AF_UNIX;
	std::memcpy(address.sun_path, path.toRawUTF8(), (size_t)path.getNumBytesAsUTF8() + 1);
	if (::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
	    ::listen(listener, 16) != 0)
		return 1;
	::chmod(path.toRawUTF8(), ::geteuid() == 0 ? 0666 : 0600);
	while (!stopping)
	{
		pollfd ready{listener, POLLIN, 0};
		if (::poll(&ready, 1, 250) != 1 || !(ready.revents & POLLIN)) continue;
		const int client = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
		if (client < 0) continue;
		const juce::ScopeGuard closeClient{[client] { ::close(client); }};
		timeval timeout{1, 500000};
		if (::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0 ||
		    ::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) != 0)
			continue;
		ucred credentials{};
		socklen_t credentialsSize = sizeof(credentials);
		if (::getsockopt(client, SOL_SOCKET, SO_PEERCRED, &credentials, &credentialsSize) != 0)
			continue;
		uint32_t size = 0;
		if (!transfer(client, &size, sizeof(size), false) || size == 0 || size > 512 * 1024)
			continue;
		juce::MemoryBlock request(size);
		if (!transfer(client, request.getData(), size, false)) continue;
		const auto response =
		    service().handle(request.getData(), request.getSize(),
		                     {(uint64_t)credentials.pid, tokenForProcess(credentials.pid)});
		uint32_t responseSize = (uint32_t)response.getSize();
		transfer(client, &responseSize, sizeof(responseSize), true);
		transfer(client, const_cast<void*>(response.getData()), responseSize, true);
	}
	return 0;
}
}  // namespace DillonBastanUpdater
