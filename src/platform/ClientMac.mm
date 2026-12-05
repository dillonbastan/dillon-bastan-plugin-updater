#include "Transport.h"

#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>
#include <xpc/xpc.h>

namespace DillonBastanUpdater
{
bool transact(const juce::MemoryBlock& request, juce::MemoryBlock& response)
{
	@autoreleasepool
	{
		auto connection = xpc_connection_create_mach_service(
		    "com.dillonbastan.plugin-updater", dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), 0);
		if (connection == nullptr) return false;
		xpc_connection_set_event_handler(connection, ^(xpc_object_t) {});
		xpc_connection_resume(connection);
		auto message = xpc_dictionary_create(nullptr, nullptr, 0);
		xpc_dictionary_set_data(message, "request", request.getData(), request.getSize());
		auto reply = xpc_connection_send_message_with_reply_sync(connection, message);
		xpc_release(message);
		bool ok = false;
		if (reply != nullptr && xpc_get_type(reply) == XPC_TYPE_DICTIONARY)
		{
			size_t size = 0;
			if (const auto* data = xpc_dictionary_get_data(reply, "response", &size);
			    data != nullptr && size <= 512 * 1024)
			{
				response.replaceAll(data, size);
				ok = true;
			}
		}
		if (reply != nullptr) xpc_release(reply);
		xpc_connection_cancel(connection);
		xpc_release(connection);
		return ok;
	}
}

bool enableService()
{
	@autoreleasepool
	{
		const juce::File registrar(
		    "/Library/Application Support/Dillon Bastan/Plugin Updater/"
		    "Dillon Bastan Updater.app/Contents/MacOS/Dillon Bastan Updater");
		if (!registrar.existsAsFile()) return false;
		juce::ChildProcess process;
		if (!process.start({registrar.getFullPathName(), "register"})) return false;
		if (!process.waitForProcessToFinish(5000)) return false;
		const int result = process.getExitCode();
		if (result == 3) [SMAppService openSystemSettingsLoginItems];
		return result == 0 || result == 3;
	}
}
}  // namespace DillonBastanUpdater
