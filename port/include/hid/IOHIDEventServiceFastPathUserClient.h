/*
 * IOHIDEventService.cpp includes this closed header (not in the
 * IOHIDFamily-2238.120.5 drop) for the fast-path user client, which serves
 * IOFastPath clients (also closed). Without it a request for that user-client
 * type fails; the standard IOHIDEventServiceUserClient is unaffected.
 */
#pragma once
#include <IOKit/IOUserClient.h>
enum { kIOHIDEventServiceFastPathUserClientType = 'HIDF' };
class IOHIDEventServiceFastPathUserClient : public IOUserClient {
	OSDeclareDefaultStructors(IOHIDEventServiceFastPathUserClient);
public:
	bool initWithTask(task_t, void *, UInt32, OSDictionary *) APPLE_KEXT_OVERRIDE { return false; }
};
