#include "winter.hpp"
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <memory>

bool Audio::open() {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> output;
    WAVEFORMATEX* raw=nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,
                                IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender,eConsole,&output)) ||
        FAILED(output->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
                                reinterpret_cast<void**>(client.GetAddressOf()))) ||
        FAILED(client->GetMixFormat(&raw))) return false;
    std::unique_ptr<WAVEFORMATEX,decltype(&CoTaskMemFree)> format(raw,CoTaskMemFree);
    WORD tag=raw->wFormatTag;
    if (tag==WAVE_FORMAT_EXTENSIBLE && raw->cbSize>=22) {
        const auto& id=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(raw)->SubFormat;
        if (id==KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) tag=WAVE_FORMAT_IEEE_FLOAT;
        if (id==KSDATAFORMAT_SUBTYPE_PCM) tag=WAVE_FORMAT_PCM;
    }
    floating=tag==WAVE_FORMAT_IEEE_FLOAT;
    bytes=raw->wBitsPerSample/8;
    channels=raw->nChannels;
    stride=raw->nBlockAlign;
    if (!(floating ? bytes==4 : tag==WAVE_FORMAT_PCM && bytes>=2 && bytes<=4)
        || !channels || stride<channels*bytes || !raw->nSamplesPerSec) return false;
    // One-pole low-pass at 140 Hz, independent of endpoint sample rate.
    alpha=1.f-expf(-879.646f/raw->nSamplesPerSec);
    return SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,
                                        1000000,0,raw,nullptr)) &&
           SUCCEEDED(client->GetService(IID_PPV_ARGS(&capture))) && SUCCEEDED(client->Start());
}
void Audio::close() {
    if (client) client->Stop();
    capture.Reset();
    client.Reset();
    low=average=envelope=0;
    retry=0;
}
Pulse Audio::sample() {
    const auto now=GetTickCount64();
    if (now<retry) return {};
    auto failed=[&] { close(); retry=now+3000; return Pulse{}; };
    if (!capture && !open()) return failed();
    float bass=0,peak=0;
    for (int packet=0;packet<32;++packet) {
        BYTE* data=nullptr;
        UINT frames=0;
        DWORD flags=0;
        HRESULT hr=capture->GetBuffer(&data,&frames,&flags,nullptr,nullptr);
        if (hr==AUDCLNT_S_BUFFER_EMPTY) break;
        if (FAILED(hr)) return failed();
        for (UINT i=0;i<frames;++i) {
            float mono=0;
            if (!(flags&AUDCLNT_BUFFERFLAGS_SILENT)) {
                for (UINT c=0;c<channels;++c) {
                    const BYTE* p=data+i*stride+c*bytes;
                    float value;
                    if (floating) memcpy(&value,p,4);
                    else {
                        // Left-align signed little-endian PCM, including packed 24-bit.
                        INT32 v=0;
                        memcpy(reinterpret_cast<BYTE*>(&v)+4-bytes,p,bytes);
                        value=v/2147483648.f;
                    }
                    mono+=value;
                    peak=std::max(peak,fabsf(value));
                }
            }
            low+=alpha*(mono/channels-low);
            bass=std::max(bass,fabsf(low));
        }
        if (FAILED(capture->ReleaseBuffer(frames))) return failed();
    }
    bool hit=peak>0.48f && peak>2.1f*average && now-lastHit>500;
    if (hit) lastHit=now;
    average+=0.12f*(peak-average);
    envelope=std::max(bass,envelope*0.84f);
    return {std::clamp((envelope-.08f)*3,0.f,1.f),hit};
}
