#include "winter.hpp"
#include <d3d11.h>

#define CHECK(call) if (FAILED(call)) return false

bool Renderer::init(HWND window, UINT width, UINT height) {
    ComPtr<ID3D11Device> gpu;
    CHECK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&gpu,nullptr,nullptr));
    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    CHECK(gpu.As(&dx));
    CHECK(dx->GetAdapter(&adapter));
    CHECK(adapter->GetParent(IID_PPV_ARGS(&factory)));

    // Keep both full-size buffers in graphics memory. No CPU readback.
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width=width;
    desc.Height=height;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count=1;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount=2;
    desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;
    CHECK(factory->CreateSwapChainForComposition(gpu.Get(),&desc,nullptr,&chain));
    CHECK(DCompositionCreateDevice(dx.Get(),IID_PPV_ARGS(&composition)));
    CHECK(composition->CreateTargetForHwnd(window,TRUE,&target));
    CHECK(composition->CreateVisual(&visual));
    CHECK(visual->SetContent(chain.Get()));
    CHECK(target->SetRoot(visual.Get()));
    CHECK(composition->Commit());

    ComPtr<ID2D1Device> device;
    CHECK(D2D1CreateDevice(dx.Get(),nullptr,&device));
    CHECK(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&context));
    ComPtr<IDXGISurface> surface;
    ComPtr<ID2D1Bitmap1> bitmap;
    CHECK(chain->GetBuffer(0,IID_PPV_ARGS(&surface)));
    const auto props=D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(desc.Format,D2D1_ALPHA_MODE_PREMULTIPLIED));
    CHECK(context->CreateBitmapFromDxgiSurface(surface.Get(),&props,&bitmap));
    context->SetTarget(bitmap.Get());
    context->SetDpi(96,96);
    CHECK(context->CreateSolidColorBrush(D2D1::ColorF(1.f,1.f,1.f),&brush));
    return true;
}
void Renderer::begin(UINT color) {
    // Reuse one tiny antialiased sprite for all flakes in the batch.
    if (tint!=color) {
        UINT pixels[16*16]{};
        for (int y=0;y<16;++y) for (int x=0;x<16;++x) {
            float a=x-7.5f,b=y-7.5f;
            // Smooth radial falloff keeps the bright centre and feathered rim.
            float t=std::clamp((8.f-sqrtf(a*a+b*b))/5.5f,0.f,1.f);
            float opacity=t*t*(3-2*t);
            UINT pixel=UINT(255*opacity)<<24;
            for (int shift:{0,8,16})
                pixel|=UINT(((color>>shift)&255)*opacity)<<shift;
            pixels[y*16+x]=pixel;
        }
        dot.Reset();
        auto props=D2D1::BitmapProperties(D2D1::PixelFormat(
            DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (SUCCEEDED(context->CreateBitmap({16,16},pixels,64,props,&dot))) tint=color;
    }
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0.f,0.f,0.f,0.f));
    brush->SetColor(D2D1::ColorF(color));
}
void Renderer::oval(float x,float y,float rx,float ry,float opacity) {
    brush->SetOpacity(opacity);
    context->FillEllipse(D2D1::Ellipse({x,y},rx,ry),brush.Get());
}
bool Renderer::present() {
    return SUCCEEDED(context->EndDraw()) && SUCCEEDED(chain->Present(1,0));
}
