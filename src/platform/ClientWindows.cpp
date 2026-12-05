#include "Transport.h"

#include <windows.h>

namespace DillonBastanUpdater
{
bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response)
{
	if (request.isEmpty() || request.getSize() > 512 * 1024) return false;
	const wchar_t* path = L"\\\\.\\pipe\\DillonBastanPluginUpdater";
	if (!::WaitNamedPipeW(path, 1500)) return false;
	const HANDLE pipe = ::CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
	                                  FILE_ATTRIBUTE_NORMAL, nullptr);
	if (pipe == INVALID_HANDLE_VALUE) return false;
	const juce::ScopeGuard close{[pipe] { ::CloseHandle(pipe); }};
	const uint32_t size = (uint32_t)request.getSize();
	DWORD written = 0;
	if (!::WriteFile(pipe, &size, sizeof(size), &written, nullptr) || written != sizeof(size) ||
	    !::WriteFile(pipe, request.getData(), size, &written, nullptr) || written != size)
		return false;
	uint32_t replySize = 0;
	DWORD read = 0;
	if (!::ReadFile(pipe, &replySize, sizeof(replySize), &read, nullptr) ||
	    read != sizeof(replySize) || replySize == 0 || replySize > 512 * 1024)
		return false;
	response.setSize(replySize, false);
	return ::ReadFile(pipe, response.getData(), replySize, &read, nullptr) && read == replySize;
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
