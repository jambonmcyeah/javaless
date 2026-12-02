"""Selected upstream source lists. Paths are relative to this package."""

BINDER_ROOT = "upstream/frameworks-native/libs/binder/"
UTILS_ROOT = "upstream/system-core/libutils/"
CUTILS_ROOT = "upstream/system-core/libcutils/"

AOSP_BINDER_INCLUDE_DIRS = [
    "include",
    BINDER_ROOT + "include",
    BINDER_ROOT + "include_private",
    BINDER_ROOT + "include_tls",
    UTILS_ROOT + "binder/include",
    UTILS_ROOT + "include",
    CUTILS_ROOT + "include",
    "upstream/system-core/libsystem/include",
    BINDER_ROOT + "liblog_stub/include",
    "upstream/bionic/libc/kernel/uapi",
]

AOSP_UTILS_SOURCES = [UTILS_ROOT + "binder/" + source for source in [
    "Errors.cpp", "RefBase.cpp", "SharedBuffer.cpp", "String16.cpp",
    "String8.cpp", "StrongPointer.cpp", "Unicode.cpp", "VectorImpl.cpp",
]] + [UTILS_ROOT + source for source in [
    "Threads.cpp", "Timers.cpp", "SystemClock.cpp", "misc.cpp",
]]

AOSP_BINDER_KERNEL_SOURCES = [BINDER_ROOT + source for source in [
    "Binder.cpp", "BpBinder.cpp", "Debug.cpp", "IInterface.cpp",
    "JavaBBinderBase.cpp", "Parcel.cpp", "ParcelFileDescriptor.cpp",
    "RecordedTransaction.cpp", "Stability.cpp", "Status.cpp", "TextOutput.cpp",
    "Utils.cpp", "file.cpp", "BufferedTextOutput.cpp", "IPCThreadState.cpp",
    "ProcessState.cpp", "Static.cpp", "IMemory.cpp", "MemoryBase.cpp",
    "MemoryDealer.cpp", "MemoryHeapBase.cpp",
]] + ["adapters/os.cpp"]

AOSP_BINDER_RPC_SOURCES = [BINDER_ROOT + source for source in [
    "FdTrigger.cpp", "RpcSession.cpp", "RpcServer.cpp", "RpcState.cpp",
    "RpcTransportRaw.cpp", "RpcTransportTls.cpp", "RpcTlsUtils.cpp", "OS_unix_base.cpp",
]]

AOSP_BINDER_SERVICE_SOURCES = [BINDER_ROOT + source for source in [
    "IServiceManager.cpp", "IServiceManagerFFI.cpp", "IShellCallback.cpp",
]]

AOSP_BINDER_DEFINES = [
    "BINDER_WITH_KERNEL_IPC",
    "ANDROID_UTILS_CALLSTACK_ENABLED=0",
]

AOSP_BINDER_COPTS = [
    "-std=c++23",
    "-Wno-attributes",
    "-fvisibility=hidden",
    "-fvisibility-inlines-hidden",
]
