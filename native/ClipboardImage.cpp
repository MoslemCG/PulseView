#include "WebViewHost.h"
#include <wincodec.h>
#include <memory>
#include <type_traits>

namespace pulse {
using Microsoft::WRL::ComPtr;
namespace {
void WriteImage(HWND owner, IStream* png) {
    Check(png->Seek({}, STREAM_SEEK_SET, nullptr), "Read window image");
    ComPtr<IWICImagingFactory> factory;
    Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&factory)), "Start Windows image decoder");
    ComPtr<IWICBitmapDecoder> decoder;
    Check(factory->CreateDecoderFromStream(png, nullptr, WICDecodeMetadataCacheOnLoad,
                                           &decoder), "Decode window image");
    ComPtr<IWICBitmapFrameDecode> frame;
    Check(decoder->GetFrame(0, &frame), "Read window frame");
    UINT width{}, height{};
    Check(frame->GetSize(&width, &height), "Read window size");
    if (!width || !height || static_cast<ULONGLONG>(width)*height > 64ull*1024*1024)
        throw std::runtime_error("Resize the window before copying this image.");
    ComPtr<IWICBitmapSource> source;
    Check(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.Get(), &source), "Convert window pixels");
    const UINT stride = width*4, bytes = stride*height;
    using Block = std::unique_ptr<std::remove_pointer_t<HGLOBAL>, decltype(&GlobalFree)>;
    Block block(GlobalAlloc(GHND, sizeof(BITMAPINFOHEADER)+bytes), GlobalFree);
    auto* header = block ? static_cast<BITMAPINFOHEADER*>(GlobalLock(block.get())) : nullptr;
    if (!header) throw std::runtime_error("Cannot allocate clipboard image.");
    header->biSize = sizeof(*header);
    header->biWidth = static_cast<LONG>(width);
    header->biHeight = -static_cast<LONG>(height); // WebView2 pixels are top down.
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = bytes;
    const auto hr = source->CopyPixels(nullptr, stride, bytes, reinterpret_cast<BYTE*>(header+1));
    GlobalUnlock(block.get());
    Check(hr, "Read window pixels");

    // Prepare everything first. Ownership transfers to Windows only on success.
    if (!OpenClipboard(owner)) throw std::runtime_error("Clipboard is busy. Try again.");
    const bool copied = EmptyClipboard() && SetClipboardData(CF_DIB, block.get());
    if (copied) block.release();
    CloseClipboard();
    if (!copied) throw std::runtime_error("Could not copy the image to the clipboard.");
}
}

void WebViewHost::CopyImage(const std::string& requestId) {
    if (!webview_ || closing_ || copying_) throw std::runtime_error("Window capture is unavailable or already in progress.");
    ComPtr<IStream> stream;
    Check(CreateStreamOnHGlobal(nullptr, TRUE, &stream), "Create window image stream");
    // Capture only our WebView. No desktop pixels, filesystem paths or arbitrary
    // image data cross the RPC boundary. Clipboard operations run on the UI STA.
    const auto handler = Microsoft::WRL::Callback<ICoreWebView2CapturePreviewCompletedHandler>(
        [this, stream, requestId](HRESULT status) -> HRESULT {
            if (!closing_) Defer([this, stream, requestId, status] {
                copying_ = false;
                try {
                    Check(status, "Capture PulseView window");
                    WriteImage(hwnd_, stream.Get());
                    Post({{"v",1},{"id",requestId},{"ok",true},{"result",Json::object()}});
                } catch (const std::exception& e) {
                    Log(std::string("Copy window image: ")+e.what());
                    Post({{"v",1},{"id",requestId},{"ok",false},{"error",{{"message",e.what()}}}});
                }
            });
            return S_OK;
        });
    Check(webview_->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
                                    stream.Get(), handler.Get()), "Request window image");
    copying_ = true;
}
}
