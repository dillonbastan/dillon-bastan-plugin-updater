#include "Service.h"

#import <Foundation/Foundation.h>
#include <libproc.h>
#include <signal.h>
#include <xpc/xpc.h>

namespace DillonBastanUpdater
{
namespace
{
uint64_t processToken(pid_t process)
{
	proc_bsdinfo info{};
	if (proc_pidinfo(process, PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != sizeof(info)) return 0;
	return ((uint64_t)info.pbi_start_tvsec << 20u) ^ (uint64_t)info.pbi_start_tvusec;
}

juce::Result run(const juce::StringArray& arguments)
{
	juce::ChildProcess process;
	if (!process.start(arguments)) return juce::Result::fail("Could not start the installer.");
	process.readAllProcessOutput();
	if (!process.waitForProcessToFinish(-1) || process.getExitCode() != 0)
		return juce::Result::fail("The macOS installer failed.");
	return juce::Result::ok();
}

void acceptConnection(xpc_connection_t peer)
{
	xpc_connection_set_event_handler(peer, ^(xpc_object_t event)
	{
		if (xpc_get_type(event) != XPC_TYPE_DICTIONARY) return;
		size_t size = 0;
		const auto* data = xpc_dictionary_get_data(event, "request", &size);
		if (data == nullptr || size > 512 * 1024) return;
		const pid_t pid = xpc_connection_get_pid(peer);
		const ProcessIdentity identity{(uint64_t)pid, processToken(pid)};
		const auto bytes = service().handle(data, size, identity);
		auto reply = xpc_dictionary_create_reply(event);
		if (reply == nullptr) return;
		xpc_dictionary_set_data(reply, "response", bytes.getData(), bytes.getSize());
		xpc_connection_send_message(peer, reply);
		xpc_release(reply);
	});
	xpc_connection_resume(peer);
}
}

bool processAlive(const ProcessIdentity& process)
{
	return process.process > 0 && ::kill((pid_t)process.process, 0) == 0 &&
	       processToken((pid_t)process.process) == process.token;
}

juce::Result verifyPlatformInstaller(const juce::File& installer, const Product& product)
{
	juce::ChildProcess check;
	if (!check.start({"/usr/sbin/pkgutil", "--check-signature", installer.getFullPathName()}))
		return juce::Result::fail("Could not verify the macOS installer.");
	const auto output = check.readAllProcessOutput();
	if (!check.waitForProcessToFinish(30000) || check.getExitCode() != 0 ||
	    !output.contains(product.macPackageSigner))
		return juce::Result::fail("The macOS installer signature is not trusted.");
	return juce::Result::ok();
}

juce::Result installPlatformPackage(const juce::File& installer, const Job&)
{
	return run({"/usr/sbin/installer", "-pkg", installer.getFullPathName(), "-target", "/"});
}

bool platformInstallIsAsynchronous() noexcept
{
	return false;
}

int runService()
{
	service();
	xpc_main(acceptConnection);
	return 0;
}
}  // namespace DillonBastanUpdater
