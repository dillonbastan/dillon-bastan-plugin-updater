#include "Transport.h"

#include <windows.h>

namespace DillonBastanUpdater
{
namespace
{
constexpr DWORD transportTimeoutMs = 1500;

bool transfer(HANDLE pipe, void* data, DWORD size, bool write)
{
	const HANDLE event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (event == nullptr) return false;
	const juce::ScopeGuard closeEvent{[event] { ::CloseHandle(event); }};
	auto* bytes = static_cast<uint8_t*>(data);
	while (size > 0)
	{
		::ResetEvent(event);
		OVERLAPPED operation{};
		operation.hEvent = event;
		DWORD count = 0;
		const BOOL started = write ? ::WriteFile(pipe, bytes, size, &count, &operation)
		                           : ::ReadFile(pipe, bytes, size, &count, &operation);
		if (!started)
		{
			if (::GetLastError() != ERROR_IO_PENDING ||
			    ::WaitForSingleObject(event, transportTimeoutMs) != WAIT_OBJECT_0 ||
			    !::GetOverlappedResult(pipe, &operation, &count, FALSE))
			{
				::CancelIoEx(pipe, &operation);
				::GetOverlappedResult(pipe, &operation, &count, TRUE);
				return false;
			}
		}
		if (count == 0) return false;
		bytes += count;
		size -= count;
	}
	return true;
}
}

bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response,
	          const juce::String& product)
{
	juce::ignoreUnused(product);
	if (request.isEmpty() || request.getSize() > 512 * 1024) return false;
	const wchar_t* path = L"\\\\.\\pipe\\DillonBastanPluginUpdater";
	if (!::WaitNamedPipeW(path, transportTimeoutMs)) return false;
	const HANDLE pipe = ::CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
	                                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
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

bool enableService(const juce::String& product)
{
	juce::ignoreUnused(product);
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
