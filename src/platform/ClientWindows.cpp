#include "Transport.h"

#include <windows.h>

namespace DillonBastanUpdater
{
namespace
{
bool transfer(HANDLE pipe, void* data, DWORD size, bool write)
{
	auto* bytes = static_cast<uint8_t*>(data);
	while (size > 0)
	{
		DWORD count = 0;
		const BOOL ok = write ? ::WriteFile(pipe, bytes, size, &count, nullptr)
		                      : ::ReadFile(pipe, bytes, size, &count, nullptr);
		if (!ok || count == 0) return false;
		bytes += count;
		size -= count;
	}
	return true;
}
}

bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response)
{
	if (request.isEmpty() || request.getSize() > 512 * 1024) return false;
	const wchar_t* path = L"\\\\.\\pipe\\DillonBastanPluginUpdater";
	if (!::WaitNamedPipeW(path, 1500)) return false;
	const HANDLE pipe = ::CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
	                                  FILE_ATTRIBUTE_NORMAL, nullptr);
	if (pipe == INVALID_HANDLE_VALUE) return false;
	const juce::ScopeGuard close{[pipe] { ::CloseHandle(pipe); }};
	uint32_t size = (uint32_t)request.getSize();
	if (!transfer(pipe, &size, sizeof(size), true) ||
	    !transfer(pipe, const_cast<void*>(request.getData()), size, true))
		return false;
	uint32_t replySize = 0;
	if (!transfer(pipe, &replySize, sizeof(replySize), false) || replySize == 0 ||
	    replySize > 512 * 1024)
		return false;
	response.setSize(replySize, false);
	return transfer(pipe, response.getData(), replySize, false);
}

bool enableService()
{
	const SC_HANDLE manager = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
	if (manager == nullptr) return false;
	const juce::ScopeGuard closeManager{[manager] { ::CloseServiceHandle(manager); }};
	const SC_HANDLE service =
	    ::OpenServiceW(manager, L"DillonBastanPluginUpdater", SERVICE_START | SERVICE_QUERY_STATUS);
	if (service == nullptr) return false;
	const juce::ScopeGuard closeService{[service] { ::CloseServiceHandle(service); }};
	if (::StartServiceW(service, 0, nullptr)) return true;
	return ::GetLastError() == ERROR_SERVICE_ALREADY_RUNNING;
}
}  // namespace DillonBastanUpdater
