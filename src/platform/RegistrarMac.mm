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
			if (service.status == SMAppServiceStatusEnabled) return 0;
			if (service.status == SMAppServiceStatusRequiresApproval) return 3;
			if (![service registerAndReturnError:&error]) return 1;
			return service.status == SMAppServiceStatusRequiresApproval ? 3 : 0;
		}
		if ([command isEqualToString:@"refresh-delayed"])
		{
			[NSThread sleepForTimeInterval:5.0];
			command = @"refresh";
		}
		if ([command isEqualToString:@"refresh"])
		{
			if (service.status != SMAppServiceStatusNotRegistered)
			{
				dispatch_semaphore_t done = dispatch_semaphore_create(0);
				__block NSError* unregisterError = nil;
				[service unregisterWithCompletionHandler:^(NSError* value)
				{
					unregisterError = value;
					dispatch_semaphore_signal(done);
				}];
				if (dispatch_semaphore_wait(done,
				                            dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC)) != 0 ||
				    unregisterError != nil)
					return 1;
			}
			if (![service registerAndReturnError:&error]) return 1;
			return service.status == SMAppServiceStatusRequiresApproval ? 3 : 0;
		}
		if ([command isEqualToString:@"unregister"])
		{
			if (service.status == SMAppServiceStatusNotRegistered) return 0;
			return [service unregisterAndReturnError:&error] ? 0 : 1;
		}
		return 2;
	}
}
