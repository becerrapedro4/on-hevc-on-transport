// ============================================================================
// ON Mobile - Opus JNI bridge
// ============================================================================
// Android ships an Opus *decoder* in MediaCodec but no Opus encoder, so the
// app links a vendored libopus through this small JNI wrapper. Encoding and
// decoding use 20 ms frames at 48 kHz (960 samples/frame), matching the
// ON Mobile audio profile.
// ============================================================================

#include <jni.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include <opus.h>

namespace {

constexpr int kFrameSamples = 960;   // 20 ms at 48 kHz
constexpr int kMaxPacket = 4000;     // generous upper bound for one Opus packet

struct EncodeHandle {
    OpusEncoder* encoder = nullptr;
    int channels = 2;
};

struct DecodeHandle {
    OpusDecoder* decoder = nullptr;
    int channels = 2;
};

jbyteArray to_byte_array(JNIEnv* env, const unsigned char* data, int size) {
    jbyteArray out = env->NewByteArray(size);
    if (out == nullptr) return nullptr;
    env->SetByteArrayRegion(out, 0, size, reinterpret_cast<const jbyte*>(data));
    return out;
}

}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_on_mobile_OpusCodec_nativeVersion(JNIEnv* env, jclass) {
    return env->NewStringUTF(opus_get_version_string());
}

JNIEXPORT jlong JNICALL
Java_com_on_mobile_OpusCodec_nativeCreateEncoder(JNIEnv*, jclass, jint sample_rate,
                                                 jint channels, jint bitrate) {
    int error = OPUS_OK;
    OpusEncoder* encoder = opus_encoder_create(sample_rate, channels, OPUS_APPLICATION_AUDIO, &error);
    if (error != OPUS_OK || encoder == nullptr) return 0;

    opus_encoder_ctl(encoder, OPUS_SET_BITRATE(bitrate));
    opus_encoder_ctl(encoder, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_MUSIC));
    opus_encoder_ctl(encoder, OPUS_SET_INBAND_FEC(0));
    opus_encoder_ctl(encoder, OPUS_SET_DTX(0));
    opus_encoder_ctl(encoder, OPUS_SET_VBR(1));

    auto* handle = new EncodeHandle();
    handle->encoder = encoder;
    handle->channels = channels;
    return reinterpret_cast<jlong>(handle);
}

JNIEXPORT jlong JNICALL
Java_com_on_mobile_OpusCodec_nativeCreateDecoder(JNIEnv*, jclass, jint sample_rate,
                                                 jint channels) {
    int error = OPUS_OK;
    OpusDecoder* decoder = opus_decoder_create(sample_rate, channels, &error);
    if (error != OPUS_OK || decoder == nullptr) return 0;

    auto* handle = new DecodeHandle();
    handle->decoder = decoder;
    handle->channels = channels;
    return reinterpret_cast<jlong>(handle);
}

JNIEXPORT jbyteArray JNICALL
Java_com_on_mobile_OpusCodec_nativeEncode(JNIEnv* env, jclass, jlong handle_ptr,
                                          jshortArray pcm, jint frame_size) {
    auto* handle = reinterpret_cast<EncodeHandle*>(handle_ptr);
    if (handle == nullptr || handle->encoder == nullptr) return nullptr;
    if (frame_size != kFrameSamples) return nullptr;

    jshort* samples = env->GetShortArrayElements(pcm, nullptr);
    if (samples == nullptr) return nullptr;

    std::vector<unsigned char> packet(kMaxPacket);
    const int encoded = opus_encode(handle->encoder, samples, frame_size, packet.data(), kMaxPacket);
    env->ReleaseShortArrayElements(pcm, samples, JNI_ABORT);
    if (encoded < 0) return nullptr;

    return to_byte_array(env, packet.data(), encoded);
}

JNIEXPORT jint JNICALL
Java_com_on_mobile_OpusCodec_nativeDecode(JNIEnv* env, jclass, jlong handle_ptr,
                                          jbyteArray packet, jshortArray out_pcm) {
    auto* handle = reinterpret_cast<DecodeHandle*>(handle_ptr);
    if (handle == nullptr || handle->decoder == nullptr) return -1;

    const jsize packet_size = env->GetArrayLength(packet);
    if (packet_size <= 0) return -1;

    jbyte* data = env->GetByteArrayElements(packet, nullptr);
    if (data == nullptr) return -1;

    const jsize out_samples = env->GetArrayLength(out_pcm) / handle->channels;
    if (out_samples < kFrameSamples) {
        env->ReleaseByteArrayElements(packet, data, JNI_ABORT);
        return -1;
    }

    jshort* pcm = env->GetShortArrayElements(out_pcm, nullptr);
    if (pcm == nullptr) {
        env->ReleaseByteArrayElements(packet, data, JNI_ABORT);
        return -1;
    }

    const int decoded = opus_decode(handle->decoder,
                                    reinterpret_cast<const unsigned char*>(data), packet_size,
                                    pcm, out_samples, /*decode_fec=*/0);

    env->ReleaseShortArrayElements(out_pcm, pcm, 0);
    env->ReleaseByteArrayElements(packet, data, JNI_ABORT);
    return decoded;
}

JNIEXPORT void JNICALL
Java_com_on_mobile_OpusCodec_nativeDestroyEncoder(JNIEnv*, jclass, jlong handle_ptr) {
    auto* handle = reinterpret_cast<EncodeHandle*>(handle_ptr);
    if (handle == nullptr) return;
    if (handle->encoder != nullptr) opus_encoder_destroy(handle->encoder);
    delete handle;
}

JNIEXPORT void JNICALL
Java_com_on_mobile_OpusCodec_nativeDestroyDecoder(JNIEnv*, jclass, jlong handle_ptr) {
    auto* handle = reinterpret_cast<DecodeHandle*>(handle_ptr);
    if (handle == nullptr) return;
    if (handle->decoder != nullptr) opus_decoder_destroy(handle->decoder);
    delete handle;
}

}  // extern "C"
