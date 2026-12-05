#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>

int main(int argc, const char* argv[])
{
	@autoreleasepool
	{
		if (argc != 2) return 2;
		NSString* command = [NSString stringWithUTF8String:argv[1]];
		SMAppService* service =
		    [SMAppService daemonServiceWithPlistName:@"com.dillonbastan.plugin-updater.plist"];
		if ([command isEqualToString:@"status"]) return (int)service.status;
		NSError* error = nil;
		if ([command isEqualToString:@"register"])
		{
			if (service.status == SMAppServiceStatusEnabled ||
			    service.status == SMAppServiceStatusRequiresApproval)
				return 0;
			return [service registerAndReturnError:&error] ? 0 : 1;
		}
		if ([command isEqualToString:@"unregister"])
		{
			if (service.status == SMAppServiceStatusNotRegistered) return 0;
			return [service unregisterAndReturnError:&error] ? 0 : 1;
		}
		return 2;
	}
}
