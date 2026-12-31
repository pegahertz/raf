#define NOMINMAX
#include "ClipFile.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#pragma comment (lib, "mfplat.lib")
#pragma comment (lib, "mfreadwrite.lib")
#pragma comment (lib, "mfuuid.lib")
#pragma comment (lib, "ole32.lib")

namespace
{
template <typename T> struct Ref { T* p = nullptr; ~Ref() { if (p) p->Release(); } T** operator&() { return &p; } T* operator->() const { return p; } };
unsigned get32 (const std::vector<char>& b, size_t i) { auto u = [&] (size_t k) { return (unsigned) (unsigned char) b[k]; }; return u (i) << 24 | u (i + 1) << 16 | u (i + 2) << 8 | u (i + 3); }
void put32 (std::vector<char>& b, size_t i, unsigned v) { for (int k = 0; k < 4; ++k) b[i + (size_t) k] = (char) (v >> (24 - 8 * k)); }

// MP4: the index (moov) is written after the pictures (mdat). In front of them the browser can start at once; every chunk offset then grows by the size of the index
void shiftOffsets (std::vector<char>& b, size_t from, size_t to, unsigned by)
{
    for (size_t i = from; i + 8 <= to;)
    {
        const size_t size = get32 (b, i); if (size < 8 || i + size > to) return; const std::string name (b.data() + i + 4, 4);
        if (name == "moov" || name == "trak" || name == "mdia" || name == "minf" || name == "stbl") shiftOffsets (b, i + 8, i + size, by);
        else if (name == "stco") { const unsigned n = get32 (b, i + 12); for (unsigned k = 0; k < n; ++k) put32 (b, i + 16 + 4 * k, get32 (b, i + 16 + 4 * k) + by); }
        i += size;
    }
}
bool indexFirst (const std::wstring& path)
{
    std::ifstream in (path, std::ios::binary); std::vector<char> b ((std::istreambuf_iterator<char> (in)), {}); in.close(); size_t moov = 0, size = 0, data = 0;
    for (size_t i = 0; i + 16 <= b.size();) { size_t n = get32 (b, i); const std::string name (b.data() + i + 4, 4); if (n == 1) n = (size_t) get32 (b, i + 8) << 32 | get32 (b, i + 12); else if (n == 0) n = b.size() - i; if (name == "moov") { moov = i; size = n; } if (name == "mdat") data = i; if (n < 8) return false; i += n; }
    if (moov == 0 || data == 0) return false; if (moov < data) return true;
    std::vector<char> index (b.begin() + (std::ptrdiff_t) moov, b.begin() + (std::ptrdiff_t) (moov + size)); shiftOffsets (index, 0, index.size(), (unsigned) size);
    std::vector<char> out (b.begin(), b.begin() + (std::ptrdiff_t) data); out.insert (out.end(), index.begin(), index.end()); out.insert (out.end(), b.begin() + (std::ptrdiff_t) data, b.begin() + (std::ptrdiff_t) moov); out.insert (out.end(), b.begin() + (std::ptrdiff_t) (moov + size), b.end());
    std::ofstream o (path, std::ios::binary | std::ios::trunc); o.write (out.data(), (std::streamsize) out.size()); return o.good();
}
}

struct ClipFile::Impl
{
    Ref<IMFSinkWriter> w; DWORD stream = 0; int width, height; LONGLONG frame = 0, count = 0; bool good = false; std::wstring path;
    bool type (IMFMediaType* t, const GUID& format, int num, int den)
    {
        return SUCCEEDED (t->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video)) && SUCCEEDED (t->SetGUID (MF_MT_SUBTYPE, format)) && SUCCEEDED (t->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive))
            && SUCCEEDED (MFSetAttributeSize (t, MF_MT_FRAME_SIZE, (UINT32) width, (UINT32) height)) && SUCCEEDED (MFSetAttributeRatio (t, MF_MT_FRAME_RATE, (UINT32) num, (UINT32) den)) && SUCCEEDED (MFSetAttributeRatio (t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1))
            && SUCCEEDED (t->SetUINT32 (MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709)) && SUCCEEDED (t->SetUINT32 (MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709)) && SUCCEEDED (t->SetUINT32 (MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709)) && SUCCEEDED (t->SetUINT32 (MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
    }
};

ClipFile::ClipFile (const std::wstring& path, int width, int height, int num, int den, int bits) : d (new Impl)
{
    d->width = width & ~1; d->height = height & ~1; d->path = path; d->frame = 10000000LL * den / num; CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED); if (FAILED (MFStartup (MF_VERSION))) return;
    if (FAILED (MFCreateSinkWriterFromURL (path.c_str(), nullptr, nullptr, &d->w))) return;
    Ref<IMFMediaType> out, in; MFCreateMediaType (&out); MFCreateMediaType (&in); if (! d->type (out.p, MFVideoFormat_H264, num, den) || ! d->type (in.p, MFVideoFormat_NV12, num, den)) return; out->SetUINT32 (MF_MT_AVG_BITRATE, (UINT32) bits); out->SetUINT32 (MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    Ref<IMFAttributes> how; MFCreateAttributes (&how, 4); how->SetUINT32 (CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_UnconstrainedVBR); how->SetUINT32 (CODECAPI_AVEncCommonMeanBitRate, (UINT32) bits); how->SetUINT32 (CODECAPI_AVEncMPVGOPSize, 250); how->SetUINT32 (CODECAPI_AVEncMPVDefaultBPictureCount, 2);
    d->good = SUCCEEDED (d->w->AddStream (out.p, &d->stream)) && SUCCEEDED (d->w->SetInputMediaType (d->stream, in.p, how.p)) && SUCCEEDED (d->w->BeginWriting());
}
ClipFile::~ClipFile() { d.reset(); MFShutdown(); CoUninitialize(); }
bool ClipFile::ok() const { return d->good; }

void ClipFile::add (const unsigned char* p, int line)
{
    if (! d->good) return; const int W = d->width, H = d->height; Ref<IMFMediaBuffer> b; Ref<IMFSample> s; const DWORD size = (DWORD) (W * H * 3 / 2); BYTE* y = nullptr;
    if (FAILED (MFCreateMemoryBuffer (size, &b)) || FAILED (b->Lock (&y, nullptr, nullptr))) { d->good = false; return; } BYTE* uv = y + W * H;
    auto byte = [] (float v) { return (BYTE) std::clamp (v + 0.5f, 0.0f, 255.0f); };
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) { const unsigned char* q = p + j * line + i * 4; y[j * W + i] = byte (16 + 0.8588f * (0.0722f * q[0] + 0.7152f * q[1] + 0.2126f * q[2])); }
    for (int j = 0; j < H; j += 2) for (int i = 0; i < W; i += 2)
    {
        float c[3] {}; for (int k = 0; k < 4; ++k) { const unsigned char* q = p + (j + (k >> 1)) * line + (i + (k & 1)) * 4; for (int n = 0; n < 3; ++n) c[n] += q[n] * 0.25f; } const float l = 0.0722f * c[0] + 0.7152f * c[1] + 0.2126f * c[2];
        uv[j / 2 * W + i] = byte (128 + 0.8784f * (c[0] - l) / 1.8556f); uv[j / 2 * W + i + 1] = byte (128 + 0.8784f * (c[2] - l) / 1.5748f);
    }
    b->Unlock(); b->SetCurrentLength (size); MFCreateSample (&s); s->AddBuffer (b.p); s->SetSampleTime (d->count * d->frame); s->SetSampleDuration (d->frame); ++d->count; if (FAILED (d->w->WriteSample (d->stream, s.p))) d->good = false;
}
bool ClipFile::finish() { if (! d->good || FAILED (d->w->Finalize())) return false; d->w->Release(); d->w.p = nullptr; return indexFirst (d->path); }
