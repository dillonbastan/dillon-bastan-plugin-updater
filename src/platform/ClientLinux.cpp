#include "Transport.h"

#include "Paths.h"

#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace DillonBastanUpdater
{
namespace
{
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
}  // namespace

bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response)
{
	if (request.isEmpty() || request.getSize() > 512 * 1024) return false;
	for (const auto& path : {socketPath(true), socketPath(false)})
	{
		if (path.isEmpty()) continue;
		const int socket = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		if (socket < 0) continue;
		const juce::ScopeGuard close{[socket] { ::close(socket); }};
		sockaddr_un address{};
		address.sun_family = AF_UNIX;
		if (path.getNumBytesAsUTF8() >= sizeof(address.sun_path)) continue;
		std::memcpy(address.sun_path, path.toRawUTF8(), (size_t)path.getNumBytesAsUTF8() + 1);
		if (::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) continue;
		uint32_t size = (uint32_t)request.getSize();
		if (!transfer(socket, &size, sizeof(size), true) ||
		    !transfer(socket, const_cast<void*>(request.getData()), size, true))
			continue;
		uint32_t replySize = 0;
		if (!transfer(socket, &replySize, sizeof(replySize), false) || replySize == 0 ||
		    replySize > 512 * 1024)
			continue;
		response.setSize(replySize, false);
		if (transfer(socket, response.getData(), replySize, false)) return true;
	}
	return false;
}

bool enableService()
{
	juce::ChildProcess process;
	if (process.start({"/usr/bin/systemctl", "--user", "start",
	                   "dillon-bastan-plugin-updater.service"}))
	{
		process.waitForProcessToFinish(5000);
		if (process.getExitCode() == 0) return true;
	}
	return juce::File(socketPath(false)).exists();
}
}  // namespace DillonBastanUpdater
