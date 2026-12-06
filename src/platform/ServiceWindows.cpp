#include <sddl.h>
#include <softpub.h>
#include <wincrypt.h>
#include <windows.h>
#include <wintrust.h>

#include <algorithm>
#include <string>
#include <vector>

#include "Service.h"

namespace DillonBastanUpdater
{
namespace
{
SERVICE_STATUS_HANDLE statusHandle{};
SERVICE_STATUS serviceStatus{};
HANDLE stopEvent{};

uint64_t tokenForProcess(DWORD process)
{
	const HANDLE handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
	if (handle == nullptr) return 0;
	FILETIME created{}, exited{}, kernel{}, user{};
	const bool ok = ::GetProcessTimes(handle, &created, &exited, &kernel, &user) != FALSE;
	::CloseHandle(handle);
	ULARGE_INTEGER value{};
	value.LowPart = created.dwLowDateTime;
	value.HighPart = created.dwHighDateTime;
	return ok ? value.QuadPart : 0;
}

bool complete(HANDLE pipe, OVERLAPPED& operation, BOOL started, DWORD& count)
{
	if (started) return true;
	if (::GetLastError() != ERROR_IO_PENDING) return false;
	const HANDLE events[]{stopEvent, operation.hEvent};
	if (::WaitForMultipleObjects(2, events, FALSE, 1500) == WAIT_OBJECT_0 + 1)
		return ::GetOverlappedResult(pipe, &operation, &count, FALSE) != FALSE;
	::CancelIoEx(pipe, &operation);
	::GetOverlappedResult(pipe, &operation, &count, TRUE);
	return false;
}

bool transfer(HANDLE pipe, void* data, DWORD size, bool write)
{
	const HANDLE event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (event == nullptr) return false;
	const juce::ScopeGuard close{[event] { ::CloseHandle(event); }};
	auto* bytes = static_cast<uint8_t*>(data);
	while (size > 0)
	{
		DWORD count = 0;
		::ResetEvent(event);
		OVERLAPPED operation{};
		operation.hEvent = event;
		const BOOL started = write ? ::WriteFile(pipe, bytes, size, &count, &operation)
		                           : ::ReadFile(pipe, bytes, size, &count, &operation);
		if (!complete(pipe, operation, started, count) || count == 0) return false;
		bytes += count;
		size -= count;
	}
	return true;
}

juce::String publisher(const juce::File& file)
{
	HCERTSTORE store = nullptr;
	HCRYPTMSG message = nullptr;
	DWORD encoding = 0, content = 0, format = 0;
	const auto path = file.getFullPathName();
	if (!::CryptQueryObject(CERT_QUERY_OBJECT_FILE, path.toWideCharPointer(),
	                        CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
	                        CERT_QUERY_FORMAT_FLAG_BINARY, 0, &encoding, &content, &format, &store,
	                        &message, nullptr))
		return {};
	const juce::ScopeGuard close{[&]
	                             {
		                             if (message != nullptr) ::CryptMsgClose(message);
		                             if (store != nullptr) ::CertCloseStore(store, 0);
	                             }};
	DWORD size = 0;
	if (!::CryptMsgGetParam(message, CMSG_SIGNER_INFO_PARAM, 0, nullptr, &size)) return {};
	std::vector<uint8_t> bytes(size);
	if (!::CryptMsgGetParam(message, CMSG_SIGNER_INFO_PARAM, 0, bytes.data(), &size)) return {};
	const auto* signer = reinterpret_cast<CMSG_SIGNER_INFO*>(bytes.data());
	CERT_INFO info{};
	info.Issuer = signer->Issuer;
	info.SerialNumber = signer->SerialNumber;
	const auto* certificate =
	    ::CertFindCertificateInStore(store, encoding, 0, CERT_FIND_SUBJECT_CERT, &info, nullptr);
	if (certificate == nullptr) return {};
	const juce::ScopeGuard free{[certificate] { ::CertFreeCertificateContext(certificate); }};
	const DWORD length =
	    ::CertGetNameStringW(certificate, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, nullptr, 0);
	if (length <= 1) return {};
	std::vector<wchar_t> name(length);
	::CertGetNameStringW(certificate, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name.data(),
	                     length);
	return juce::String(name.data());
}

juce::Result run(const juce::File& installer)
{
	std::wstring command =
	    L"\"" + std::wstring(installer.getFullPathName().toWideCharPointer()) + L"\" /S";
	std::vector<wchar_t> mutableCommand(command.begin(), command.end());
	mutableCommand.push_back(L'\0');
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	auto start = [&](DWORD flags)
	{
		process = {};
		std::copy(command.begin(), command.end(), mutableCommand.begin());
		mutableCommand.back() = L'\0';
		return ::CreateProcessW(installer.getFullPathName().toWideCharPointer(),
		                        mutableCommand.data(), nullptr, nullptr, FALSE, flags, nullptr,
		                        nullptr, &startup, &process) != FALSE;
	};
	if (!start(CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB | CREATE_UNICODE_ENVIRONMENT) &&
	    !start(CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT))
		return juce::Result::fail("Could not start the Windows installer.");
	::CloseHandle(process.hThread);
	::CloseHandle(process.hProcess);
	return juce::Result::ok();
}

void setServiceState(DWORD state, DWORD error = NO_ERROR)
{
	serviceStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
	serviceStatus.dwCurrentState = state;
	serviceStatus.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0;
	serviceStatus.dwWin32ExitCode = error;
	::SetServiceStatus(statusHandle, &serviceStatus);
}

void WINAPI control(DWORD code)
{
	if (code == SERVICE_CONTROL_STOP)
	{
		setServiceState(SERVICE_STOP_PENDING);
		::SetEvent(stopEvent);
	}
}

void serve()
{
	PSECURITY_DESCRIPTOR descriptor = nullptr;
	if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(
	        L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)", SDDL_REVISION_1, &descriptor, nullptr))
		return;
	const juce::ScopeGuard free{[descriptor] { ::LocalFree(descriptor); }};
	SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
	while (::WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0)
	{
		const HANDLE pipe = ::CreateNamedPipeW(
		    L"\\\\.\\pipe\\DillonBastanPluginUpdater", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
		    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
		    PIPE_UNLIMITED_INSTANCES, 512 * 1024, 512 * 1024, 1000, &security);
		if (pipe == INVALID_HANDLE_VALUE) break;
		const HANDLE event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (event == nullptr)
		{
			::CloseHandle(pipe);
			break;
		}
		OVERLAPPED connection{};
		connection.hEvent = event;
		const BOOL connected = ::ConnectNamedPipe(pipe, &connection);
		const DWORD error = connected ? ERROR_SUCCESS : ::GetLastError();
		bool accepted = connected || error == ERROR_PIPE_CONNECTED;
		if (!accepted && error == ERROR_IO_PENDING)
		{
			const HANDLE events[]{stopEvent, event};
			DWORD count = 0;
			accepted = ::WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1 &&
			           ::GetOverlappedResult(pipe, &connection, &count, FALSE);
			if (!accepted)
			{
				::CancelIoEx(pipe, &connection);
				::GetOverlappedResult(pipe, &connection, &count, TRUE);
			}
		}
		::CloseHandle(event);
		if (accepted)
		{
			uint32_t size = 0;
			if (transfer(pipe, &size, sizeof(size), false) && size > 0 && size <= 512 * 1024)
			{
				juce::MemoryBlock request(size);
				if (transfer(pipe, request.getData(), size, false))
				{
					ULONG process = 0;
					::GetNamedPipeClientProcessId(pipe, &process);
					const auto response = service().handle(request.getData(), request.getSize(),
					                                       {process, tokenForProcess(process)});
					uint32_t responseSize = (uint32_t)response.getSize();
					transfer(pipe, &responseSize, sizeof(responseSize), true);
					transfer(pipe, const_cast<void*>(response.getData()), responseSize, true);
					uint8_t finished = 0;
					transfer(pipe, &finished, 1, false);
				}
			}
		}
		::DisconnectNamedPipe(pipe);
		::CloseHandle(pipe);
	}
}

void WINAPI serviceMain(DWORD, wchar_t**)
{
	statusHandle = ::RegisterServiceCtrlHandlerW(L"DillonBastanPluginUpdater", control);
	if (statusHandle == nullptr) return;
	stopEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (stopEvent == nullptr)
	{
		setServiceState(SERVICE_STOPPED, ::GetLastError());
		return;
	}
	setServiceState(SERVICE_RUNNING);
	service();
	serve();
	setServiceState(SERVICE_STOPPED);
	::CloseHandle(stopEvent);
}
}  // namespace

bool processAlive(const ProcessIdentity& process)
{
	return process.process > 0 && tokenForProcess((DWORD)process.process) == process.token;
}

juce::Result verifyPlatformInstaller(const juce::File& installer, const Product& product)
{
	WINTRUST_FILE_INFO fileInfo{};
	fileInfo.cbStruct = sizeof(fileInfo);
	const auto path = installer.getFullPathName();
	fileInfo.pcwszFilePath = path.toWideCharPointer();
	WINTRUST_DATA trust{};
	trust.cbStruct = sizeof(trust);
	trust.dwUIChoice = WTD_UI_NONE;
	trust.fdwRevocationChecks = WTD_REVOKE_NONE;
	trust.dwUnionChoice = WTD_CHOICE_FILE;
	trust.pFile = &fileInfo;
	trust.dwStateAction = WTD_STATEACTION_VERIFY;
	trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
	GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
	const LONG result = ::WinVerifyTrust(nullptr, &policy, &trust);
	trust.dwStateAction = WTD_STATEACTION_CLOSE;
	::WinVerifyTrust(nullptr, &policy, &trust);
	if (result != ERROR_SUCCESS || publisher(installer) != product.windowsPublisher)
		return juce::Result::fail("The Windows installer signature is not trusted.");
	return juce::Result::ok();
}

juce::Result preparePlatformPackage(const juce::File&)
{
	return juce::Result::ok();
}

juce::Result installPlatformPackage(const juce::File& installer, const Job&)
{
	return run(installer);
}

bool platformInstallIsAsynchronous() noexcept
{
	return true;
}

int runService()
{
	SERVICE_TABLE_ENTRYW table[]{{const_cast<wchar_t*>(L"DillonBastanPluginUpdater"), serviceMain},
	                             {nullptr, nullptr}};
	return ::StartServiceCtrlDispatcherW(table) ? 0 : (int)::GetLastError();
}
}  // namespace DillonBastanUpdater
