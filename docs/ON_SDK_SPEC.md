# ON SDK Specification (v0.1)

## Overview
The ON SDK provides stable interfaces for building audiovisual applications on the ON (Over-Network) ecosystem. This specification defines the C API, C++ wrapper, language bindings, and all required support materials.

## C API (Stable Binary Interface)

### Version and Initialization
```c
// ON SDK version
#define ON_SDK_MAJOR 0
#define ON_SDK_MINOR 1
#define ON_SDK_PATCH 0
#define ON_SDK_VERSION "0.1.0"

// Initialize SDK (call once at program start)
ON_Error on_sdk_init(void);

// Clean up SDK (call once at program exit)
void on_sdk_cleanup(void);
```

### Session Management
```c
// Create a new session
ON_Session* on_session_create(
    const ON_SessionConfig* config);

// Destroy a session
void on_session_destroy(ON_Session* session);

// Session configuration
typedef struct {
    int profile;          // 0=LAN, 1=WAN
    int codec_id;        // ON_CodecID
    int width;
    int height;
    int fps_num;
    int fps_den;
    int bitrate_target;  // bps
    int bitrate_max;     // bps
    char local_identity[64];  // optional hostname/UUID
} ON_SessionConfig;

// Session states
typedef enum {
    ON_SESSION_STATE_IDLE,
    ON_SESSION_STATE_CONNECTING,
    ON_SESSION_STATE_ONLINE,
    ON_SESSION_STATE_DISCONNECTED,
    ON_SESSION_STATE_TERMINATED,
} ON_SessionState;

// Get current session state
ON_SessionState on_session_get_state(ON_Session* session);

// Set state change callback
typedef void (ON_CALLBACK* ON_SessionStateCallback)(ON_Session* session, ON_SessionState old_state, void* user_data);
void on_session_set_state_callback(
    ON_Session* session,
    ON_SessionStateCallback callback,
    void* user_data);
```

### Publisher (Transmitter) API
```c
// Create a publisher for a stream
ON_Publisher* on_publisher_create(
    ON_Session* session,
    const ON_PublisherConfig* config);

// Destroy publisher
void on_publisher_destroy(ON_Publisher* publisher);

// Publisher configuration
typedef struct {
    char stream_name[128];     // identifier for this stream
    ON_CodecID codec;          // H.264, HEVC, AV1, ONC
    int width;
    int height;
    int fps_num;
    int fps_den;
    int bitrate_target;        // bps, target
    int bitrate_max;           // bps, maximum
    int qp;                    // quantizer (10-51, lower=better)
    int gop_size;              // frames between keyframes (1=I-only)
    int priority;              // 1-7, 7=highest
    int enable_fec;            // 1=enable optional FEC
} ON_PublisherConfig;

// Start publishing (begins transport)
ON_Error on_publisher_start(ON_Publisher* publisher);

// Stop publishing
void on_publisher_stop(ON_Publisher* publisher);

// Get publisher statistics
typedef struct {
    int64_t frames_sent;
    int64_t frames_lost;
    int64_t bytes_sent;
    int64_t bytes_retransmitted;
    double packet_loss_pct;
    double jitter_ms;
    double rtt_ms;
    double bitrate_current;  // bps, current measured
    double bitrate_peak;     // bps, peak observed
} ON_PublisherStats;

ON_Error on_publisher_get_stats(
    ON_Publisher* publisher,
    ON_PublisherStats* stats);
```

### Subscriber (Receiver) API
```c
// Create a subscriber for a stream
ON_Subscriber* on_subscriber_create(
    ON_Session* session,
    const ON_SubscriberConfig* config);

// Destroy subscriber
void on_subscriber_destroy(ON_Subscriber* subscriber);

// Subscriber configuration
typedef struct {
    char stream_name[128];     // which stream to receive
    ON_CodecID codec;          // preferred codec (ONC, H.264, etc.)
    int width;                 // desired output width (0=any)
    int height;                // desired output height (0=any)
    int fps_num;               // desired FPS (0=any, use with fps_den)
    int fps_den;               // desired FPS denominator
    int audio_channels;        // 1=mono, 2=stereo, up to 32
    int audio_sample_rate;     // 48000 professional standard
    void* user_window;         // window handle for video rendering
    ON_SubscribeCallback* callback;  // see below
} ON_SubscriberConfig;

// Subscription callback types
typedef void (ON_CALLBACK* ON_FrameCallback)(
    void* user_data,
    const uint8_t* frame,       // decoded RGB/RGBA frame data
    int width,
    int height,
    int64_t timestamp_us);      // capture timestamp

typedef void (ON_CALLBACK* ON_StatsCallback)(
    void* user_data,
    const ON_SubscriberStats* stats);

typedef void (ON_CALLBACK* ON_ConnectionCallback)(
    void* user_data,
    ON_SessionState state);

// Set frame callback (decoded video frames)
void on_subscriber_set_frame_callback(
    ON_Subscriber* subscriber,
    ON_FrameCallback callback,
    void* user_data);

// Set stats callback (per-stream statistics)
void on_subscriber_set_stats_callback(
    ON_Subscriber* subscriber,
    ON_StatsCallback callback,
    void* user_data);

// Set connection callback (session state changes)
void on_subscriber_set_connection_callback(
    ON_Subscriber* subscriber,
    ON_ConnectionCallback callback,
    void* user_data);

// Start subscribing (connect to session)
ON_Error on_subscriber_start(ON_Subscriber* subscriber);

// Stop subscribing
void on_subscriber_stop(ON_Subscriber* subscriber);

// Get subscriber statistics
typedef struct {
    int64_t frames_received;
    int64_t frames_dropped;
    int64_t bytes_received;
    double packet_loss_pct;
    double jitter_ms;
    double rtt_ms;
    double bitrate_current;
    double bitrate_peak;
} ON_SubscriberStats;

ON_Error on_subscriber_get_stats(
    ON_Subscriber* subscriber,
    ON_SubscriberStats* stats);
```

### Packet API (Low-Level)
```c
// ON Packet (from encoder or transport)
typedef struct {
    uint8_t version;           // must be 1
    uint16_t type;             // packet type (DATA, NACK, etc.)
    uint16_t stream_id;        // stream identifier
    uint32_t frame_id;         // frame identifier
    uint32_t seq_num;          // sequence number
    uint32_t timestamp;        // capture timestamp (ms)
    uint16_t payload_len;
    uint8_t payload[1];        // variable-length payload (must allocate payload_len+1)
} ON_Packet;

// Get packet payload (caller must ensure space for payload_len+1)
ON_Error on_packet_get_payload(
    ON_Packet* packet,
    const uint8_t** out_payload,
    uint16_t* out_len);

// Free packet (when done)
void on_packet_free(ON_Packet* packet);

// Encode packet to binary buffer (for transmission)
ON_Error on_packet_encode(
    ON_Packet* packet,
    uint8_t* out_buffer,
    uint16_t* out_buffer_len);

// Decode packet from binary buffer
ON_Error on_packet_decode(
    const uint8_t* buffer,
    uint16_t buffer_len,
    ON_Packet* out_packet);
```

### Error Handling
```c
// Error codes (stable across versions)
typedef enum {
    ON_OK = 0,
    ON_ERROR_INVALID_PARAM = 1,
    ON_ERROR_INVALID_STATE = 2,
    ON_ERROR_MEMORY = 3,
    ON_ERROR_CODEC_UNSUPPORTED = 4,
    ON_ERROR_BITSTREAM_CORRUPT = 5,
    ON_ERROR_NOT_FOUND = 6,
    ON_ERROR_VERSION_MISMATCH = 7,
    ON_ERROR_SESSION_NOT_ACTIVE = 8,
    ON_ERROR_SUBSCRIBER_NOT_CONNECTED = 9,
    ON_ERROR_PUBLISHER_NOT_RUNNING = 10,
} ON_Error;

// Error string (for logging/UI)
const char* on_error_to_string(ON_Error error);
```

### Global Functions
```c
// Load/save session configuration from file
ON_Error on_sdk_load_config(const char* filepath);
ON_Error on_sdk_save_config(const char* filepath);

// Set global logger (optional, defaults to stderr)
typedef void (ON_CALLBACK* ON_Logger)(void* user_data, const char* message);
void on_sdk_set_logger(ON_Logger logger, void* user_data);

// Get SDK version string
const char* on_sdk_get_version(void);

// Register global extension (plugin API)
ON_Error on_sdk_register_extension(const char* name, void* extension);
```

## C++ API (Wrapper Classes)

### Namespace: ON

```cpp
// Version
inline std::string version() { return "0.1.0"; }

// Session class
class Session {
public:
    virtual ~Session() = default;
    virtual Error state() const = 0;
    virtual Error setStateCallback(
        std::function<void(State, State, void*)> callback,
        void* user_data) = 0;
    virtual Error start() = 0;
    virtual Error stop() = 0;
};

// Publisher class
class Publisher {
public:
    virtual ~Publisher() = default;
    virtual Error start() = 0;
    virtual Error stop() = 0;
    virtual Error submitFrame(
        const uint8_t* frame,     // RGBA or RGB interleaved
        int width,
        int height,
        int64_t timestamp_us) = 0;
    virtual Error getStats(
        PublisherStats& stats) = 0;
};

// Subscriber class
class Subscriber {
public:
    virtual ~Subscriber() = default;
    virtual Error start() = 0;
    virtual Error stop() = 0;
    virtual Error setFrameCallback(
        std::function<void(
            const uint8_t* frame,
            int width,
            int height,
            int64_t timestamp_us)> callback,
        void* user_data) = 0;
    virtual Error setStatsCallback(
        std::function<void(const SubscriberStats&)> callback,
        void* user_data) = 0;
    virtual Error setConnectionCallback(
        std::function<void(State)> callback,
        void* user_data) = 0;
    virtual Error getStats(
        SubscriberStats& stats) = 0;
};

// Packet class (low-level)
class Packet {
public:
    virtual ~Packet() = default;
    virtual Error encode(std::vector<uint8_t>& buf) = 0;
    virtual Error decode(const uint8_t* buf, size_t len) = 0;
    uint8_t version() const;
    uint16_t type() const;
    uint16_t streamId() const;
    uint32_t frameId() const;
    uint32_t seqNum() const;
    uint32_t timestamp() const;
    const uint8_t* payload() const;
    size_t payloadSize() const;
};
```

## C# Bindings (via SWIG or Hand-Written Wrappers)

### ON_SDK C# Namespace
```csharp
namespace ON_SDK {
    
    // Version
    public static class Version {
        public const int Major = 0;
        public const int Minor = 1;
        public const int Patch = 0;
        public const string Full = "0.1.0";
    }
    
    // Error codes
    public enum Error : int {
        OK = 0,
        InvalidParam = 1,
        InvalidState = 2,
        Memory = 3,
        CodecUnsupported = 4,
        BitstreamCorrupt = 5,
        NotFound = 6,
        VersionMismatch = 7,
        SessionNotActive = 8,
        SubscriberNotConnected = 9,
        PublisherNotRunning = 10
    }
    
    // Session state
    public enum SessionState : int {
        Idle = 0,
        Connecting = 1,
        Online = 2,
        Disconnected = 3,
        Terminated = 4
    }
    
    // Session configuration
    public class SessionConfig {
        public int Profile;          // 0=LAN, 1=WAN
        public CodecId Codec;        // H264, HEVC, AV1, ONC
        public int Width;
        public int Height;
        public int FpsNum;
        public int FpsDen;
        public int BitrateTarget;    // bps
        public int BitrateMax;       // bps
        public string LocalIdentity; // hostname/UUID
    }
    
    // Publisher configuration
    public class PublisherConfig {
        public string StreamName;    // identifier
        public CodecId Codec;
        public int Width;
        public int Height;
        public int FpsNum;
        public int FpsDen;
        public int BitrateTarget;    // bps
        public int BitrateMax;       // bps
        public int Qp;               // 10-51
        public int GopSize;          // frames between keyframes
        public int Priority;         // 1-7, 7=highest
        public bool EnableFec;       // enable FEC
    }
    
    // Subscriber configuration
    public class SubscriberConfig {
        public string StreamName;
        public CodecId Codec;
        public int Width;
        public int Height;
        public int FpsNum;
        public int FpsDen;
        public int AudioChannels;    // 1=mono, 2=stereo, up to 32
        public int AudioSampleRate;  // 48000
        public IntPtr UserWindow;    // render target
    }
    
    // Packet structure
    public struct Packet {
        public byte Version;
        public ushort Type;
        public ushort StreamId;
        public uint FrameId;
        public uint SeqNum;
        public uint Timestamp;
        public ushort PayloadLen;
        public byte[] Payload;      // variable length
    }
    
    // Publisher stats
    public class PublisherStats {
        public long FramesSent;
        public long FramesLost;
        public long BytesSent;
        public long BytesRetransmitted;
        public double PacketLossPct;
        public double JitterMs;
        public double RttMs;
        public double BitrateCurrent;  // bps
        public double BitratePeak;     // bps
    }
    
    // Subscriber stats
    public class SubscriberStats {
        public long FramesReceived;
        public long FramesDropped;
        public long BytesReceived;
        public double PacketLossPct;
        public double JitterMs;
        public double RttMs;
        public double BitrateCurrent;  // bps
        public double BitratePeak;     // bps
    }
    
    // Codec identifiers
    public enum CodecId : int {
        H264 = 1,
        HEVC = 2,
        AV1 = 3,
        ONC = 4,
        JPEG = 0
    }
    
    // Session state changed event
    public delegate void SessionStateChangedHandler(
        SessionState newState,
        SessionState oldState,
        object userData);
    
    // Frame received event handler
    public delegate void FrameReceivedHandler(
        byte[] frame,     // RGB or RGBA interleaved
        int width,
        int height,
        long timestampUs);
    
    // Stats update event handler
    public delegate void StatsUpdatedHandler(
        PublisherStats or SubscriberStats stats);
    
    // Connection state change event handler
    public delegate void ConnectionStateChangedHandler(
        SessionState newState);
}
```

## Python Bindings (via ctypes)

### ON_SDK Python Module
```python
import ctypes
import sys

# Load the shared library
if sys.platform.startswith('win'):
    sdk_lib = ctypes.CDLL('on_sdk.dll')
elif sys.platform.startswith('linux'):
    sdk_lib = ctypes.CDLL('libon_sdk.so')
else:
    sdk_lib = ctypes.CDLL('libon_sdk.dylib')

# Set return types and argument types as needed...
```

### Key Ctypes Definitions
```python
# ON_Error
ON_OK = 0
ON_INVALID_PARAM = 1
ON_INVALID_STATE = 2
ON_MEMORY = 3
ON_CODEC_UNSUPPORTED = 4
ON_BITSTREAM_CORRUPT = 5
ON_NOT_FOUND = 6
ON_VERSION_MISMATCH = 7
ON_SESSION_NOT_ACTIVE = 8
ON_SUBSCRIBER_NOT_CONNECTED = 9
ON_PUBLISHER_NOT_RUNNING = 10

# ON_SessionState
ON_SESSION_STATE_IDLE = 0
ON_SESSION_STATE_CONNECTING = 1
ON_SESSION_STATE_ONLINE = 2
ON_SESSION_STATE_DISCONNECTED = 3
ON_SESSION_STATE_TERMINATED = 4

# ON_CodecID
ON_CODEC_JPEG = 0
ON_CODEC_H264 = 1
ON_CODEC_HEVC = 2
ON_CODEC_AV1 = 3
ON_CODEC_ONC = 4

# ON_Packet types
ON_PACKET_DATA = 1
ON_PACKET_NACK = 2
ON_PACKET_FEC = 3
ON_PACKET_SESSION_INIT = 4
ON_PACKET_SESSION_ACCEPT = 5
ON_PACKET_SESSION_TERMINATE = 6
ON_PACKET_HEARTBEAT = 7
ON_PACKET_STATS = 8

# Configuration structures (as ctypes classes)
class ON_SessionConfig(ctypes.Structure):
    _fields_ = [
        ("profile", ctypes.c_int),
        ("codec_id", ctypes.c_int),
        ("width", ctypes.c_int),
        ("height", ctypes.c_int),
        ("fps_num", ctypes.c_int),
        ("fps_den", ctypes.c_int),
        ("bitrate_target", ctypes.c_int),
        ("bitrate_max", ctypes.c_int),
        ("local_identity", ctypes.c_char * 64),
    ]

class ON_PublisherConfig(ctypes.Structure):
    _fields_ = [
        ("stream_name", ctypes.c_char * 128),
        ("codec_id", ctypes.c_int),
        ("width", ctypes.c_int),
        ("height", ctypes.c_int),
        ("fps_num", ctypes.c_int),
        ("fps_den", ctypes.c_int),
        ("bitrate_target", ctypes.c_int),
        ("bitrate_max", ctypes.c_int),
        ("qp", ctypes.c_int),
        ("gop_size", ctypes.c_int),
        ("priority", ctypes.c_int),
        ("enable_fec", ctypes.c_int),
    ]

# ... more bindings as needed
```

## Android Kotlin/JNI API

### ON SDK Module Structure
- `on_sdk.jar` - Java API (generated from C API headers)
- `libon_sdk.so` - Native library (ARM64, x86_64)
- JNI bridge: Kotlin ↔ C++

### Key Kotlin APIs

```kotlin
// SDK version
val ON.SDK_VERSION = "0.1.0"

// Session state
enum class SessionState { IDLE, CONNECTING, ONLINE, DISCONNECTED, TERMINATED }

// Session configuration
data class SessionConfig(
    val profile: Int = 0,           // 0 = LAN, 1 = WAN
    val codec: CodecId = CodecId.ONC,
    val width: Int = 1920,
    val height: Int = 1080,
    val fpsNum: Int = 30,
    val fpsDen: Int = 1,
    val bitrateTarget: Int = 5000000,   // 5 Mbps
    val bitrateMax: Int = 10000000,   // 10 Mbps
    val localIdentity: String = ""
)

// Codec identifiers
enum class CodecId { JPEG = 0, H264 = 1, HEVC = 2, AV1 = 3, ONC = 4 }

// Publisher configuration
data class PublisherConfig(
    val streamName: String = "default",
    val codec: CodecId = CodecId.ONC,
    val width: Int = 1920,
    val height: Int = 1080,
    val fpsNum: Int = 30,
    val fpsDen: Int = 1,
    val bitrateTarget: Int = 5000000,
    val bitrateMax: Int = 10000000,
    val qp: Int = 25,
    val gopSize: Int = 1,
    val priority: Int = 4,
    val enableFec: Boolean = false
)

// Subscriber configuration
data class SubscriberConfig(
    val streamName: String = "default",
    val codec: CodecId = CodecId.ONC,
    val width: Int = 1920,
    val height: Int = 1080,
    val fpsNum: Int = 30,
    val fpsDen: Int = 1,
    val audioChannels: Int = 2,
    val audioSampleRate: Int = 48000,
    val userWindow: View? = null
)

// Packet (low-level data structure)
data class Packet(
    val version: Byte = 1,
    val type: Int = ON_PACKET_DATA,
    val streamId: Int = 0,
    val frameId: Int = 0,
    val seqNum: Int = 0,
    val timestamp: Int = 0,
    val payload: ByteArray = emptyByteArray
)

// Publisher stats
data class PublisherStats(
    val framesSent: Long = 0,
    val framesLost: Long = 0,
    val bytesSent: Long = 0,
    val bytesRetransmitted: Long = 0,
    val packetLossPct: Double = 0.0,
    val jitterMs: Double = 0.0,
    val rttMs: Double = 0.0,
    val bitrateCurrent: Double = 0.0,
    val bitratePeak: Double = 0.0
)

// Subscriber stats
data class SubscriberStats(
    val framesReceived: Long = 0,
    val framesDropped: Long = 0,
    val bytesReceived: Long = 0,
    val packetLossPct: Double = 0.0,
    val jitterMs: Double = 0.0,
    val rttMs: Double = 0.0,
    val bitrateCurrent: Double = 0.0,
    val bitratePeak: Double = 0.0
)

// Callback interfaces
interface OnFrameCallback: (frame: ByteArray, width: Int, height: Int, timestampUs: Long) -> Unit
interface OnStatsCallback: (stats: PublisherStats or SubscriberStats) -> Unit
interface OnConnectionCallback: (state: SessionState) -> Unit

// Main SDK class
class ONSDK {
    companion object {
        fun init(): ONSDK // Initialize SDK
        fun cleanup(): Unit // Clean up SDK
        
        fun createSession(config: SessionConfig): Session // Create session
        fun createPublisher(session: Session, config: PublisherConfig): Publisher // Create publisher
        fun createSubscriber(session: Session, config: SubscriberConfig): Subscriber // Create subscriber
    }
    
    // State changes
    open val state: SessionState get() // Current session state
    open val onStateChanged: (SessionState) -> Unit // State change callback
    
    // Publisher operations
    open fun start(): Unit // Start publishing
    fun stop(): Unit // Stop publishing
    fun submitFrame(frame: ByteArray, width: Int, height: Int, timestampUs: Long): Unit // Send frame
    fun getStats(): PublisherStats // Get publisher statistics
    
    // Subscriber operations
    open fun start(): Unit // Start subscribing/connecting
    fun stop(): Unit // Stop subscribing
    fun setFrameCallback(callback: OnFrameCallback) // Set video frame callback
    fun setStatsCallback(callback: OnStatsCallback) // Set stats callback
    fun setConnectionCallback(callback: OnConnectionCallback) // Set connection callback
    fun getStats(): SubscriberStats // Get subscriber statistics
}
```

### JNI Layer (C++)

```cpp
// JNI registration functions
extern "C" JNIEXPORT jint JNICALL
Java_com_freebuff_on_sdk_ONSDK_init(JNIEnv* env, jobject thiz);

extern "C" JNIEXPORT jint JNICALL
Java_com_freebuff_on_sdk_ONSDK_cleanup(JNIEnv* env, jobject thiz);

extern "C" JNIEXPORT jobject JNICALL
Java_com_freebuff_on_sdk_ONSDK_createSession(
    JNIEnv* env, jobject thiz, jint profile, jint codec, jint width, jint height,
    jint fpsNum, jint fpsDen, jint bitrateTarget, jint bitrateMax, jstring localIdentity);

extern "C" JNIEXPORT jobject JNICALL
Java_com_freebuff_on_sdk_ONSDK_createPublisher(
    JNIEnv* env, jobject thiz, jobject session, jint streamName, jint codec,
    jint width, jint height, jint fpsNum, jint fpsDen, jint bitrateTarget,
    jint bitrateMax, jint qp, jint gopSize, jint priority, jint enableFec);

extern "C" JNIEXPORT jobject JNICALL
Java_com_freebuff_on_sdk_ONSDK_createSubscriber(
    JNIEnv* env, jobject thiz, jobject session, jint streamName, jint codec,
    jint width, jint height, jint fpsNum, jint fpsDen, jint audioChannels,
    jint audioSampleRate, jobject userWindow);

// Frame callback registration
extern "C" JNIEXPORT void JNICALL
Java_com_freebuff_on_sdk_ONSDK_setFrameCallback(
    JNIEnv* env, jobject thiz, jobject callback);

// Stats callback registration
extern "C" JNIEXPORT void JNICALL
Java_com_freebuff_on_sdk_ONSDK_setStatsCallback(
    JNIEnv* env, jobject thiz, jobject callback);

// Connection callback registration
extern "C" JNIEXPORT void JNICALL
Java_com_freebuff_on_sdk_ONSDK_setConnectionCallback(
    JNIEnv* env, jobject thiz, jobject callback);
```

## Documentation Requirements

### Header Files
- `on_sdk.h` - C API complete header
- `on_sdk_cpp.hpp` - C++ wrapper header
- `on_sdk.cs` - C# bindings file
- `on_sdk.py` - Python bindings file
- `on_sdk_kt.py` - Kotlin/JNI bridging documentation

### Example Programs
- `examples/sender.c` - Minimal sender using C API
- `examples/receiver.c` - Minimal receiver using C API
- `examples/sender.py` - Python sender
- `examples/receiver.py` - Python receiver
- `examples/sender.cs` - C# sender
- `examples/receiver.cs` - C# receiver
- `examples/sender_kt.kt` - Kotlin Android sender
- `examples/receiver_kt.kt` - Kotlin Android receiver

### Binary Libraries
- `libon_sdk.a` - Static library (link-time)
- `libon_sdk.so` - Shared library (runtime)
- `on_sdk.dll` - Windows dynamic library
- Platform-specific flavors: Windows, Linux, Android ARM64, macOS

### Error Codes Table (All Languages)
| Value | Meaning |
|-------|---------|
| 0 | ON_OK - success |
| 1 | ON_ERROR_INVALID_PARAM - bad function argument |
| 2 | ON_ERROR_INVALID_STATE - operation not allowed in current state |
| 3 | ON_ERROR_MEMORY - allocation failure |
| 4 | ON_ERROR_CODEC_UNSUPPORTED - requested codec not available |
| 5 | ON_ERROR_BITSTREAM_CORRUPT - damaged packet data |
| 6 | ON_ERROR_NOT_FOUND - requested resource not found |
| 7 | ON_ERROR_VERSION_MISMATCH - protocol or SDK version mismatch |
| 8 | ON_ERROR_SESSION_NOT_ACTIVE - session not in online state |
| 9 | ON_ERROR_SUBSCRIBER_NOT_CONNECTED - subscriber not connected to session |
| 10 | ON_ERROR_PUBLISHER_NOT_RUNNING - publisher not started |

### Versioning Policy
- Major version: breaking API changes
- Minor version: new functionality, backwards compatible
- Patch version: bug fixes, no API change
- Binary compatibility: C API stable within minor version
- Documentation updated with each release

### Compatibility Tests
- Build and run all examples on: Windows, Linux, Android (emulator + device), macOS
- Cross-language interoperability: C sender → Python receiver, C# subscriber → etc.
- ABI stability: no struct layout changes within minor versions
- ABI test suite included in repository tests/

## Build and Packaging

### C API Header
- Single header: `include/on_sdk.h` (all declarations)
- Include guard: `ON_SDK_H`
- Doxygen-generated documentation: `docs/sdk_api.html`

### Shared Library Naming
- Windows: `on_sdk.dll`
- Linux: `libon_sdk.so`
- macOS: `libon_sdk.dylib`
- Android: `libon_sdk.so` (ARM64, x86_64)

### CMake Integration
```cmake
# Find ON SDK
find_package(ON SDK REQUIRED)

# Link against SDK
target_link_libraries(your_target PRIVATE ON::SDK)

# Include directories
target_include_directories(your_target PRIVATE ${ON_INCLUDE_DIR})

# SDK dependencies (none for core, optional for backends)
```

### Android.mk (for NDK build)
```makefile
LOCAL_MODULE := on_sdk
LOCAL_SRC_FILES := libon_sdk.so
LOCAL_EXPORT_C_INCLUDE_DIRS := ${LOCAL_PATH}/include
LOCAL_ARM_MODE := arm
```

### vcpkg Integration (optional)
```powershell
# Install ON SDK
vcpkg install on_sdk

# Use in CMake
set(TOOLCHAIN_PATH "C:/vcpkg/vcpkg")
set(CMAKE_TOOLCHAIN_FILE "${TOOLCHAIN_PATH}/toolchain-windows-x64.cmake")
find_package(on_sdk CONFIG)
```

## Security Considerations

### Session Security
- TLS mutual authentication for session establishment
- Session keys derived from TLS handshake
- Per-session sequence numbers (not reusable)
- Replay protection via sequence numbers + timestamps

### Data Protection
- SRTP/SRTP-over-UDP for media transport
- AES-256-GCM for confidentiality + integrity
- Keys never exposed through API (handled internally)
- Optional ONC bitstream encryption (future)

### Memory Safety
- All API functions validate input parameters
- No buffer overflows possible (sized reads/writes)
- Memory errors returned as ON_ERROR_MEMORY
- Valgrind/ASan sanitized builds for core modules

## Performance Guidelines

### Throughput Targets (per connection)
- **LAN**: 100 Mbps sustained (1080p60, H.264 medium)
- **WAN**: 20 Mbps sustained (1080p60, H.264 medium, adaptive bitrate)
- **ONC LIVE**: 15-30% lower bitrate than H.264 at same perceived quality
- **ONC EFFICIENT**: comparable to H.264 high profile

### Latency Targets
- **LAN glass-to-glass**: 20-50 ms (engineering target)
- **WAN glass-to-glass**: 50-150 ms
- **Encode + transport**: < 8 ms (LAN), < 20 ms (WAN)
- **Decode**: < 5 ms (GPU), < 15 ms (CPU, same resolution)

### Memory Usage
- **Per-stream buffer**: 50-100 MB max (depends on resolution/bitrate)
- **Total memory**: 500 MB - 2 GB typical application usage
- **Frame queue depth**: max 30 frames per source (bounded)
- **No unbounded allocations** in any module

## Change Log and Migration

### v0.1.0 (initial release)
- C API stable
- Session establishment (LAN/WAN)
- ONC Stage A intra-frame encoding/decoding
- H.264, HEVC, AV1 reference backends
- Basic session stats (RTT, loss, jitter)
- mDNS/DNS-SD discovery (LAN only)
- C API, C++ wrapper, C# bindings, Python bindings
- Kotlin/JNI API

### Migration from v0.0.x (if applicable)
- Protocol version byte now required in all packets
- Session config includes profile field (LAN/WAN)
- New error codes: VERSION_MISMATCH, SESSION_NOT_ACTIVE
- FEC optional, opt-in via publisher config
- QP range documented (10-51, previously undefined)

### Breaking Changes Between Minor Versions
- Announced in release notes 60 days prior
- Migration guide provided
- Old API deprecated, removed after 2 minor versions
- Binary compatibility maintained within minor series
