#include "Transport.h"

#include "Paths.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace DillonBastanUpdater
{
namespace
{
constexpr int transportTimeoutMs = 1500;

bool transfer(int socket, void* data, size_t size, bool write)
{
	auto* bytes = static_cast<uint8_t*>(data);
	while (size > 0)
	{
		const auto result = write ? ::send(socket, bytes, size, MSG_NOSIGNAL)
		                          : ::recv(socket, bytes, size, 0);
		if (result <= 0) return false;
		bytes += result;
		size -= (size_t)result;
	}
	return true;
}

bool prefersUserService(const juce::String& product)
{
	juce::String application;
	if (product == "immanence-plugin")
		application = "Immanence";
	else if (product == "iota-plugin")
		application = "Iota II";
	else if (product == "entanglement-plugin")
		application = "Entanglement";
	if (application.isEmpty()) return false;

	const auto configured = juce::SystemStats::getEnvironmentVariable("XDG_CONFIG_HOME", {});
	const auto root = configured.isNotEmpty()
	                      ? juce::File(configured)
	                      : juce::File::getSpecialLocation(juce::File::userHomeDirectory)
	                            .getChildFile(".config");
	return root.getChildFile("Dillon Bastan")
	    .getChildFile(application)
	    .getChildFile("Updates")
	    .getChildFile("install-scope.txt")
	    .loadFileAsString()
	    .trim()
	    .equalsIgnoreCase("user");
}

bool connectWithTimeout(int socket, const sockaddr_un& address)
{
	if (::connect(socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
		return true;
	if (errno != EINPROGRESS) return false;
	pollfd descriptor{socket, POLLOUT, 0};
	if (::poll(&descriptor, 1, transportTimeoutMs) != 1) return false;
	int error = 0;
	socklen_t size = sizeof(error);
	return ::getsockopt(socket, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0;
}
}  // namespace

bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response,
	          const juce::String& product)
{
	if (request.isEmpty() || request.getSize() > 512 * 1024) return false;
	const auto path = socketPath(prefersUserService(product));
	if (path.isNotEmpty())
	{
		const int socket = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
		if (socket < 0) return false;
		const juce::ScopeGuard close{[socket] { ::close(socket); }};
		sockaddr_un address{};
		address.sun_family = AF_UNIX;
		if (path.getNumBytesAsUTF8() >= sizeof(address.sun_path)) return false;
		std::memcpy(address.sun_path, path.toRawUTF8(), (size_t)path.getNumBytesAsUTF8() + 1);
		if (!connectWithTimeout(socket, address)) return false;
		const int flags = ::fcntl(socket, F_GETFL, 0);
		if (flags < 0 || ::fcntl(socket, F_SETFL, flags & ~O_NONBLOCK) != 0) return false;
		timeval timeout{transportTimeoutMs / 1000, (transportTimeoutMs % 1000) * 1000};
		::setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
		::setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
		uint32_t size = (uint32_t)request.getSize();
		if (!transfer(socket, &size, sizeof(size), true) ||
		    !transfer(socket, const_cast<void*>(request.getData()), size, true))
			return false;
		uint32_t replySize = 0;
		if (!transfer(socket, &replySize, sizeof(replySize), false) || replySize == 0 ||
		    replySize > 512 * 1024)
			return false;
		response.setSize(replySize, false);
		if (transfer(socket, response.getData(), replySize, false)) return true;
	}
	return false;
}

bool enableService(const juce::String& product)
{
	if (prefersUserService(product))
	{
		juce::ChildProcess process;
		if (process.start({"/usr/bin/systemctl", "--user", "start",
		                   "dillon-bastan-plugin-updater.service"}))
		{
			process.waitForProcessToFinish(5000);
			if (process.getExitCode() == 0) return true;
		}
	}
	return juce::File(socketPath(false)).exists();
}
}  // namespace DillonBastanUpdater
