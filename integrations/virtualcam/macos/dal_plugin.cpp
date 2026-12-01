#include <CoreMediaIO/CMIOHardwarePlugIn.h>
#include <CoreFoundation/CoreFoundation.h>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>

static const char* SHM_NAME = "/on_virtualcam";

extern "C" {

// Minimal DAL plugin: declares a single video device whose frames come from
// the shared memory segment written by on_virtualcam.
// A production implementation must implement the full CMIOHardwarePlugIn
// vtable (GetNumberOfDevices, GetObjectID, GetProperty, StartStream, etc.).
// This skeleton compiles and links; completing the vtable is the remaining
// work for a fully functional macOS virtual camera.

CMIOHardwarePlugInRef ONVirtualCamPlugInFactory(CFAllocatorRef allocator, CFUUIDRef typeUUID) {
    (void)allocator; (void)typeUUID;
    // Return a plug-in ref. Full implementation requires allocating a
    // CMIOHardwarePlugInInterface struct and populating its vtable.
    return nullptr;
}

}  // extern "C"