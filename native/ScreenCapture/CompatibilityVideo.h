#pragma once
#include "GpuVideo.h"
#include "CompatibilityPixels.h"

namespace fengyin::screen {
class DesktopFrame {
    HDC desktop=nullptr, surface=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
    RECT bounds{};
    Size size{};
    void* pixels=nullptr;
public:
    void open(RECT source, Size output) {
        bounds=source;
        size=output;
        desktop=GetDC(nullptr);
        if(!desktop)throw std::runtime_error("兼容录屏无法访问当前桌面");
        surface=CreateCompatibleDC(desktop);
        if(!surface)throw std::runtime_error("兼容录屏无法创建画面缓冲");
        BITMAPINFO format{};
        format.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        format.bmiHeader.biWidth=size.width;
        format.bmiHeader.biHeight=-size.height;
        format.bmiHeader.biPlanes=1;
        format.bmiHeader.biBitCount=32;
        format.bmiHeader.biCompression=BI_RGB;
        bitmap=CreateDIBSection(desktop,&format,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!bitmap||!pixels)throw std::runtime_error("兼容录屏无法分配画面缓冲");
        previous=SelectObject(surface,bitmap);
        if(!previous||previous==HGDI_ERROR)throw std::runtime_error("兼容录屏无法选择画面缓冲");
        SetStretchBltMode(surface,COLORONCOLOR);
    }
    void update() {
        if(!StretchBlt(surface,0,0,size.width,size.height,desktop,bounds.left,bounds.top,
                       bounds.right-bounds.left,bounds.bottom-bounds.top,SRCCOPY|CAPTUREBLT)
           || !GdiFlush())
            throw std::runtime_error("兼容录屏无法读取当前显示器画面");
    }
    const std::uint32_t* data() const {return static_cast<const std::uint32_t*>(pixels);}
    ~DesktopFrame() {
        if(surface&&previous&&previous!=HGDI_ERROR)SelectObject(surface,previous);
        if(bitmap)DeleteObject(bitmap);
        if(surface)DeleteDC(surface);
        if(desktop)ReleaseDC(nullptr,desktop);
    }
};

class CompatibilityVideo {
    ComPtr<IMFSinkWriter> writer;
    Size size{};
    DWORD stream=0;
public:
    FrameHealth health{compatibilityFps};
    void open(const std::wstring& path,Size dimensions) {
        size=dimensions;
        ComPtr<IMFAttributes> attrs;
        checked(MFCreateAttributes(&attrs,2));
        checked(attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS,FALSE));
        checked(attrs->SetUINT32(MF_LOW_LATENCY,TRUE));
        checked(MFCreateSinkWriterFromURL(path.c_str(),nullptr,attrs.Get(),&writer),"创建兼容录屏文件");
        ComPtr<IMFMediaType> out,in;
        checked(MFCreateMediaType(&out));
        checked(out->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        checked(out->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264));
        checked(out->SetUINT32(MF_MT_AVG_BITRATE,compatibilityBitrate));
        checked(out->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
        checked(MFSetAttributeSize(out.Get(),MF_MT_FRAME_SIZE,size.width,size.height));
        checked(MFSetAttributeRatio(out.Get(),MF_MT_FRAME_RATE,compatibilityFps,1));
        checked(MFSetAttributeRatio(out.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1));
        checked(out->SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709));
        checked(out->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235));
        checked(writer->AddStream(out.Get(),&stream));
        checked(MFCreateMediaType(&in));
        checked(out->CopyAllItems(in.Get()));
        checked(in->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
        checked(in->SetUINT32(MF_MT_DEFAULT_STRIDE,size.width));
        checked(writer->SetInputMediaType(stream,in.Get(),nullptr),"配置兼容 H.264 编码");
        checked(writer->BeginWriting(),"启动兼容 H.264 编码");
    }
    void submit(const std::uint32_t* bgra,std::int64_t time) {
        const auto bytes=DWORD(std::size_t(size.width)*size.height*3/2);
        ComPtr<IMFMediaBuffer> buffer;
        checked(MFCreateMemoryBuffer(bytes,&buffer));
        BYTE* data=nullptr;
        checked(buffer->Lock(&data,nullptr,nullptr));
        compatibilityNv12(bgra,data,size);
        checked(buffer->Unlock());
        checked(buffer->SetCurrentLength(bytes));
        ComPtr<IMFSample> sample;
        checked(MFCreateSample(&sample));
        checked(sample->AddBuffer(buffer.Get()));
        checked(sample->SetSampleTime(time));
        checked(sample->SetSampleDuration(second/compatibilityFps));
        checked(writer->WriteSample(stream,sample.Get()));
        health.observe(time);
    }
    void close() {
        if(writer){auto hr=health.frames?writer->Finalize():S_OK;writer.Reset();checked(hr);}
    }
    ~CompatibilityVideo(){try{close();}catch(...){}}
};
}
