#pragma once
#include "CompatibilityVideo.h"
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <filesystem>
#include <optional>
#include <vector>

namespace fengyin::screen {
namespace capture = winrt::Windows::Graphics::Capture;
namespace directX = winrt::Windows::Graphics::DirectX;

struct CaptureAdapter {
    ComPtr<IDXGIAdapter1> device;
    std::string name;
    bool ownsMonitor=false;
};

inline std::vector<CaptureAdapter> captureAdapters(HMONITOR monitor) {
    ComPtr<IDXGIFactory1> factory;
    checked(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"枚举录屏显卡");
    std::vector<CaptureAdapter> result;
    for(UINT index=0;;++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto hr=factory->EnumAdapters1(index,&adapter);
        if(hr==DXGI_ERROR_NOT_FOUND)break;
        checked(hr);
        DXGI_ADAPTER_DESC1 desc{};
        if(FAILED(adapter->GetDesc1(&desc)) ||
           (desc.Flags & (DXGI_ADAPTER_FLAG_SOFTWARE|DXGI_ADAPTER_FLAG_REMOTE)))continue;
        bool ownsMonitor=false;
        for(UINT outputIndex=0;;++outputIndex) {
            ComPtr<IDXGIOutput> output;
            if(FAILED(adapter->EnumOutputs(outputIndex,&output)))break;
            DXGI_OUTPUT_DESC screen{};
            if(SUCCEEDED(output->GetDesc(&screen)) && screen.AttachedToDesktop && screen.Monitor==monitor) {
                ownsMonitor=true;
                break;
            }
        }
        result.push_back({adapter,winrt::to_string(desc.Description),ownsMonitor});
    }
    std::stable_partition(result.begin(),result.end(),[](const CaptureAdapter& candidate){return candidate.ownsMonitor;});
    return result;
}

class VideoCapture {
    RECT bounds;
    std::unique_ptr<GpuVideo> gpu;
    std::unique_ptr<CompatibilityVideo> compatible;
    DesktopFrame desktop;
    capture::Direct3D11CaptureFramePool pool{nullptr};
    capture::GraphicsCaptureSession session{nullptr};
    capture::Direct3D11CaptureFrame held{nullptr};
    ComPtr<ID3D11Texture2D> texture;
public:
    std::string adapterName, hardwareFailures;
    explicit VideoCapture(RECT monitorBounds):bounds(monitorBounds){}
    bool isHardware() const {return bool(gpu);}
    int frameRate() const {return isHardware()?fps:compatibilityFps;}
    const FrameHealth& health() const {return isHardware()?gpu->health:compatible->health;}
    std::string encoder() const {return isHardware()?gpu->encoder:"Media Foundation software H264";}

    void startHardware(const CaptureAdapter& adapter,HMONITOR monitor) {
        adapterName=adapter.name;
        gpu=std::make_unique<GpuVideo>();
        gpu->initialise(bounds.right-bounds.left,bounds.bottom-bounds.top,false,adapter.device.Get());
        ComPtr<IDXGIDevice> dxgi;
        checked(gpu->getDevice()->QueryInterface(IID_PPV_ARGS(&dxgi)));
        ComPtr<::IInspectable> inspect;
        checked(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),&inspect));
        auto projected=winrt::com_ptr<::IInspectable>(inspect.Detach(),winrt::take_ownership_from_abi)
            .as<directX::Direct3D11::IDirect3DDevice>();
        auto factory=winrt::get_activation_factory<capture::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        capture::GraphicsCaptureItem item{nullptr};
        checked(factory->CreateForMonitor(monitor,winrt::guid_of<capture::GraphicsCaptureItem>(),winrt::put_abi(item)),
                "打开待录制显示器");
        pool=capture::Direct3D11CaptureFramePool::CreateFreeThreaded(projected,directX::DirectXPixelFormat::B8G8R8A8UIntNormalized,2,item.Size());
        session=pool.CreateCaptureSession(item);
        session.StartCapture();
    }
    void finishHardwarePreparation(const std::filesystem::path& path) {
        gpu->convert(texture.Get(),0);
        gpu->open(path.wstring());
    }
    void startCompatibility(const std::filesystem::path& path) {
        const auto size=canvas(bounds.right-bounds.left,bounds.bottom-bounds.top,1280,720);
        compatible=std::make_unique<CompatibilityVideo>();
        desktop.open(bounds,size);
        desktop.update();
        compatible->open(path.wstring(),size);
    }
    std::optional<std::int64_t> nextFrame() {
        if(!gpu) {
            desktop.update();
            return qpc();
        }
        auto frame=pool.TryGetNextFrame();
        if(!frame)return std::nullopt;
        for(int n=0;n<2;++n) {
            auto newer=pool.TryGetNextFrame();
            if(!newer)break;
            frame.Close();
            frame=std::move(newer);
        }
        const auto size=frame.ContentSize();
        if(size.Width!=bounds.right-bounds.left||size.Height!=bounds.bottom-bounds.top)
            throw std::runtime_error("Display geometry changed; recording stopped");
        const auto timestamp=frame.SystemRelativeTime().count();
        texture.Reset();
        if(held)held.Close();
        held=std::move(frame);
        auto access=held.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        checked(access->GetInterface(IID_PPV_ARGS(&texture)));
        return timestamp;
    }
    void submit(std::int64_t time) {
        if(gpu)gpu->submit(texture.Get(),time);
        else compatible->submit(desktop.data(),time);
    }
    void stopFrames() {
        texture.Reset();
        if(held){held.Close();held=nullptr;}
        if(session){session.Close();session=nullptr;}
        if(pool){pool.Close();pool=nullptr;}
    }
    void close() {
        if(gpu)gpu->close();
        else if(compatible)compatible->close();
    }
    ~VideoCapture(){try{stopFrames();}catch(...){}}
};

inline std::unique_ptr<VideoCapture> prepareCompatibility(RECT bounds,const std::filesystem::path& path,
                                                            std::string hardwareFailures) {
    if(hardwareFailures.empty())hardwareFailures="未发现可用的实体显卡";
    auto compatible=std::make_unique<VideoCapture>(bounds);
    try {compatible->startCompatibility(path);}
    catch(const winrt::hresult_error& error) {
        throw std::runtime_error("硬件录屏不可用，兼容录屏也无法启动："+winrt::to_string(error.message()));
    }catch(const std::exception& error){
        throw std::runtime_error(std::string("硬件录屏不可用，兼容录屏也无法启动：")+error.what());
    }
    compatible->hardwareFailures=std::move(hardwareFailures);
    return compatible;
}

template<class Cancelled>
std::unique_ptr<VideoCapture> prepareVideo(HMONITOR monitor,RECT bounds,const std::filesystem::path& path,
                                           Cancelled cancelled,std::int64_t& heldStamp) {
    std::vector<CaptureAdapter> adapters;
    std::string failures;
    try {adapters=captureAdapters(monitor);}
    catch(const winrt::hresult_error& error){failures=winrt::to_string(error.message());}
    catch(const std::exception& error){failures=error.what();}
    const auto discardPreparation=[&] {
        // The file belongs to this freshly allocated session. No performance
        // has been recorded and no audio has started during these attempts.
        std::filesystem::remove(path);
    };
    const auto deadline=qpc()+8*second;
    for(const auto& adapter:adapters) {
        if(cancelled())return {};
        if(qpc()>=deadline)break;
        try {
            auto capture=std::make_unique<VideoCapture>(bounds);
            capture->startHardware(adapter,monitor);
            const auto frameDeadline=std::min(deadline,qpc()+second*2);
            while(qpc()<frameDeadline) {
                if(cancelled())return {};
                if(const auto frame=capture->nextFrame()) {
                    capture->finishHardwarePreparation(path);
                    heldStamp=*frame;
                    capture->hardwareFailures=failures;
                    return capture;
                }
                Sleep(5);
            }
            throw std::runtime_error("未收到首帧画面");
        }catch(const winrt::hresult_error& error){
            failures+=adapter.name+": "+winrt::to_string(error.message())+"; ";
        }catch(const std::exception& error){
            failures+=adapter.name+": "+error.what()+"; ";
        }
        discardPreparation();
    }
    if(cancelled())return {};
    auto compatible=prepareCompatibility(bounds,path,std::move(failures));
    heldStamp=qpc();
    return compatible;
}
}
