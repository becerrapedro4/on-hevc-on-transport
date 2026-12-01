#include <streams.h>
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <vector>

// I420 subtype GUID (not always in older SDKs)
static const GUID MEDIASUBTYPE_I420_LOCAL =
{ 0x30323449, 0x0000, 0x0010, { 0x80,0x00,0x00,0xAA,0x00,0x38,0x9B,0x71 } };

// {12345678-9ABC-DEF0-1234-56789ABCDEF0}
static const GUID CLSID_ONVirtualCam =
{ 0x12345678, 0x9ABC, 0xDEF0, { 0x12,0x34,0x56,0x78,0x9A,0xBC,0xDE,0xF0 } };

static const wchar_t* PIPE_NAME = L"\\\\.\\pipe\\on_virtualcam";

class CVirtualCamStream : public CSourceStream {
public:
    CVirtualCamStream(HRESULT* phr, CSource* pParent, LPCWSTR pName);
    ~CVirtualCamStream();

    HRESULT FillBuffer(IMediaSample* pSample) override;
    HRESULT DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pRequest) override;
    HRESULT CheckMediaType(const CMediaType* pmt) override;
    HRESULT GetMediaType(int iPosition, CMediaType* pmt) override;
    HRESULT SetMediaType(const CMediaType* pmt) override;

private:
    bool connect_pipe();
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    int width_ = 1280;
    int height_ = 720;
    int fps_ = 30;
    std::vector<BYTE> frame_;
    REFERENCE_TIME frame_duration_ = 333333;  // 100ns units, ~30fps
};

class CVirtualCamFilter : public CSource {
public:
    static CUnknown* WINAPI CreateInstance(LPUNKNOWN lpunk, HRESULT* phr);
private:
    CVirtualCamFilter(LPUNKNOWN lpunk, HRESULT* phr);
};

CVirtualCamStream::CVirtualCamStream(HRESULT* phr, CSource* pParent, LPCWSTR pName)
    : CSourceStream(NAME("ON Virtual Cam Stream"), phr, pParent, pName) {
    // Read header from pipe (width, height, fps).
    connect_pipe();
    frame_.resize(static_cast<size_t>(width_) * height_ * 3 / 2);
}

CVirtualCamStream::~CVirtualCamStream() {
    if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
}

bool CVirtualCamStream::connect_pipe() {
    pipe_ = CreateFileW(PIPE_NAME, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe_ == INVALID_HANDLE_VALUE) return false;
    DWORD read = 0;
    uint8_t hdr[12];
    if (ReadFile(pipe_, hdr, 12, &read, nullptr) && read == 12) {
        uint32_t w = 0, h = 0, f = 0;
        for (int i = 0; i < 4; ++i) { w |= (uint32_t)hdr[i] << (i * 8); }
        for (int i = 0; i < 4; ++i) { h |= (uint32_t)hdr[4 + i] << (i * 8); }
        for (int i = 0; i < 4; ++i) { f |= (uint32_t)hdr[8 + i] << (i * 8); }
        if (w > 0 && h > 0) { width_ = (int)w; height_ = (int)h; }
        if (f > 0) { fps_ = (int)f; frame_duration_ = 10000000LL / fps_; }
    }
    return true;
}

HRESULT CVirtualCamStream::GetMediaType(int iPosition, CMediaType* pmt) {
    if (iPosition < 0) return E_INVALIDARG;
    if (iPosition > 0) return VFW_S_NO_MORE_ITEMS;
    VIDEOINFOHEADER* vih = (VIDEOINFOHEADER*)pmt->AllocFormatBuffer(sizeof(VIDEOINFOHEADER));
    if (!vih) return E_OUTOFMEMORY;
    ZeroMemory(vih, sizeof(VIDEOINFOHEADER));
    vih->AvgTimePerFrame = frame_duration_;
    vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih->bmiHeader.biWidth = width_;
    vih->bmiHeader.biHeight = height_;
    vih->bmiHeader.biPlanes = 1;
    vih->bmiHeader.biBitCount = 12;  // I420
    vih->bmiHeader.biCompression = MAKEFOURCC('I','4','2','0');
    vih->bmiHeader.biSizeImage = width_ * height_ * 3 / 2;
    pmt->SetType(&MEDIATYPE_Video);
    pmt->SetSubtype(&MEDIASUBTYPE_I420_LOCAL);
    pmt->SetFormatType(&FORMAT_VideoInfo);
    pmt->SetTemporalCompression(FALSE);
    return S_OK;
}

HRESULT CVirtualCamStream::CheckMediaType(const CMediaType* pmt) {
    if (pmt->majortype != MEDIATYPE_Video) return S_FALSE;
    return S_OK;
}

HRESULT CVirtualCamStream::SetMediaType(const CMediaType* /*pmt*/) {
    return S_OK;
}

HRESULT CVirtualCamStream::DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pRequest) {
    pRequest->cBuffers = 2;
    pRequest->cbBuffer = width_ * height_ * 3 / 2;
    ALLOCATOR_PROPERTIES actual;
    return pAlloc->SetProperties(pRequest, &actual);
}

HRESULT CVirtualCamStream::FillBuffer(IMediaSample* pSample) {
    if (pipe_ == INVALID_HANDLE_VALUE) {
        if (!connect_pipe()) return S_FALSE;
    }
    DWORD read = 0;
    size_t total = frame_.size();
    size_t got = 0;
    while (got < total) {
        if (!ReadFile(pipe_, frame_.data() + got, (DWORD)(total - got), &read, nullptr) || read == 0) {
            // reconnect
            CloseHandle(pipe_); pipe_ = INVALID_HANDLE_VALUE;
            return S_FALSE;
        }
        got += read;
    }
    BYTE* pData = nullptr;
    pSample->GetPointer(&pData);
    memcpy(pData, frame_.data(), total);
    pSample->SetActualDataLength((long)total);

    REFERENCE_TIME start = 0, stop = frame_duration_;
    // monotonic timestamps
    static REFERENCE_TIME t = 0;
    start = t;
    stop = t + frame_duration_;
    t = stop;
    pSample->SetTime(&start, &stop);
    return S_OK;
}

CVirtualCamFilter::CVirtualCamFilter(LPUNKNOWN lpunk, HRESULT* phr)
    : CSource(NAME("ON Virtual Camera"), lpunk, CLSID_ONVirtualCam, phr) {
    (void)phr;
    m_paStreams = (CSourceStream**)new CVirtualCamStream*[1];
    m_paStreams[0] = new CVirtualCamStream(phr, this, L"ON Virtual Camera");
    m_iStreams = 1;
}

CUnknown* WINAPI CVirtualCamFilter::CreateInstance(LPUNKNOWN lpunk, HRESULT* phr) {
    return new CVirtualCamFilter(lpunk, phr);
}

// Registration helpers (used by regsvr32).
STDAPI DllRegisterServer() {
    return AMovieDllRegisterServer2(TRUE);
}
STDAPI DllUnregisterServer() {
    return AMovieDllRegisterServer2(FALSE);
}

extern "C" BOOL WINAPI DllEntryPoint(HINSTANCE, ULONG, LPVOID);
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved) {
    return DllEntryPoint(hModule, reason, reserved);
}