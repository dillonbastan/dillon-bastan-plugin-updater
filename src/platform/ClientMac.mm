#include "Transport.h"

#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>
#include <xpc/xpc.h>

#include <memory>

namespace DillonBastanUpdater
{
namespace
{
struct ReplyState
{
	ReplyState() : completed(dispatch_semaphore_create(0)) {}
	~ReplyState()
	{
		if (reply != nullptr) xpc_release(reply);
#if !OS_OBJECT_USE_OBJC
		dispatch_release(completed);
#endif
	}

	dispatch_semaphore_t completed;
	xpc_object_t reply{nullptr};
};
}

bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response,
	          const juce::String& product)
{
	juce::ignoreUnused(product);
	@autoreleasepool
	{
		if (request.isEmpty() || request.getSize() > 512 * 1024) return false;
		auto queue = dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
		auto connection = xpc_connection_create_mach_service(
		    "com.dillonbastan.plugin-updater", queue, XPC_CONNECTION_MACH_SERVICE_PRIVILEGED);
		if (connection == nullptr) return false;
		xpc_connection_set_event_handler(connection, ^(xpc_object_t) {});
		xpc_connection_resume(connection);
		auto message = xpc_dictionary_create(nullptr, nullptr, 0);
		xpc_dictionary_set_data(message, "request", request.getData(), request.getSize());
		auto state = std::make_shared<ReplyState>();
		xpc_connection_send_message_with_reply(connection, message, queue, ^(xpc_object_t reply)
		{
			state->reply = xpc_retain(reply);
			dispatch_semaphore_signal(state->completed);
		});
		xpc_release(message);
		const bool completed = dispatch_semaphore_wait(
		                           state->completed,
		                           dispatch_time(DISPATCH_TIME_NOW, 1500 * NSEC_PER_MSEC)) == 0;
		bool ok = false;
		if (completed && state->reply != nullptr &&
		    xpc_get_type(state->reply) == XPC_TYPE_DICTIONARY)
		{
			size_t size = 0;
			if (const auto* data = xpc_dictionary_get_data(state->reply, "response", &size);
			    data != nullptr && size <= 512 * 1024)
			{
				response.replaceAll(data, size);
				ok = true;
			}
		}
		xpc_connection_cancel(connection);
		xpc_release(connection);
		return ok;
	}
}

bool enableService(const juce::String& product)
{
	return enableMacService(product) != EnableResult::failed;
}

EnableResult enableMacService(const juce::String& product)
{
	juce::ignoreUnused(product);
	@autoreleasepool
	{
		const juce::File registrar(
		    "/Library/Application Support/Dillon Bastan/Plugin Updater/"
		    "Dillon Bastan Updater.app/Contents/MacOS/Dillon Bastan Updater");
		if (!registrar.existsAsFile()) return EnableResult::failed;
		juce::ChildProcess process;
		if (!process.start({registrar.getFullPathName(), "register"})) return EnableResult::failed;
		if (!process.waitForProcessToFinish(5000)) return EnableResult::failed;
		const int result = process.getExitCode();
		if (result == 3)
			dispatch_async(dispatch_get_main_queue(), ^{ [SMAppService openSystemSettingsLoginItems]; });
		if (result == 0) return EnableResult::enabled;
		return result == 3 ? EnableResult::approvalRequired : EnableResult::failed;
	}
}
}
