#include "ScreenCapture.h"

#include <algorithm>

#include "Desktop.h"

namespace tsuzuku::viewer_bench {

namespace {

QString HResultText(const char* what, HRESULT result)
{
    return QStringLiteral("%1 failed (0x%2)")
        .arg(QLatin1String(what))
        .arg(static_cast<quint32>(result), 8, 16, QLatin1Char('0'));
}

}  // namespace

bool ScreenCapture::Open(HMONITOR monitor, QString* error)
{
    monitor_ = monitor;
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    HRESULT result = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(result)) {
        *error = HResultText("CreateDXGIFactory1", result);
        return false;
    }
    // The adapter the screen is connected to: a laptop's other graphics
    // processor cannot duplicate it.
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    Microsoft::WRL::ComPtr<IDXGIOutput> output;
    bool found = false;
    for (UINT a = 0; !found && factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) !=
                                   DXGI_ERROR_NOT_FOUND;
         ++a) {
        for (UINT o = 0;
             adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND;
             ++o) {
            DXGI_OUTPUT_DESC description{};
            if (SUCCEEDED(output->GetDesc(&description)) && description.Monitor == monitor) {
                found = true;
                break;
            }
        }
    }
    if (!found) {
        *error = QStringLiteral("the screen is not on any graphics adapter (DXGI)");
        return false;
    }
    result = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                               D3D11_SDK_VERSION, device_.ReleaseAndGetAddressOf(), nullptr,
                               context_.ReleaseAndGetAddressOf());
    if (FAILED(result)) {
        *error = HResultText("D3D11CreateDevice", result);
        return false;
    }
    result = output.As(&output_);
    if (FAILED(result)) {
        *error = HResultText("IDXGIOutput1", result);
        return false;
    }
    if (!Duplicate(error)) {
        return false;
    }
    return CatchUp(error);  // the screen as it is
}

int ScreenCapture::GetRefreshRate() const
{
    const DXGI_RATIONAL& rate = description_.ModeDesc.RefreshRate;
    return rate.Denominator == 0
               ? 0
               : static_cast<int>(static_cast<double>(rate.Numerator) / rate.Denominator + 0.5);
}

bool ScreenCapture::Duplicate(QString* error)
{
    duplication_.Reset();
    const HRESULT result = output_->DuplicateOutput(device_.Get(), duplication_.GetAddressOf());
    if (FAILED(result)) {
        duplication_.Reset();
        switch (result) {
            case E_ACCESSDENIED:
                *error = QStringLiteral(
                    "the screen cannot be watched now (a UAC prompt or the lock screen?)");
                break;
            case DXGI_ERROR_UNSUPPORTED:
                *error = QStringLiteral(
                    "Desktop Duplication does not work for this screen from this graphics "
                    "processor: with two of them, set tsuzuku-viewer-bench.exe to the "
                    "power-saving one in Windows' graphics settings");
                break;
            case DXGI_ERROR_NOT_CURRENTLY_AVAILABLE:
                *error = QStringLiteral(
                    "too many programs watch the screen now: close recording programs");
                break;
            case DXGI_ERROR_SESSION_DISCONNECTED:
                *error = QStringLiteral("the screen cannot be watched over Remote Desktop");
                break;
            default:
                *error = HResultText("DuplicateOutput", result);
                break;
        }
        return false;
    }
    duplication_->GetDesc(&description_);
    if (description_.Rotation != DXGI_MODE_ROTATION_IDENTITY &&
        description_.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED) {
        *error = QStringLiteral("the screen is rotated: turn it back for measuring");
        duplication_.Reset();
        return false;
    }
    return true;
}

std::optional<ScreenCapture::Frame> ScreenCapture::Next(int timeout_ms, QString* error)
{
    if (!duplication_ && !Duplicate(error)) {
        return std::nullopt;
    }
    DXGI_OUTDUPL_FRAME_INFO info{};
    Microsoft::WRL::ComPtr<IDXGIResource> resource;
    HRESULT result = duplication_->AcquireNextFrame(static_cast<UINT>(std::max(0, timeout_ms)),
                                                    &info, resource.GetAddressOf());
    if (result == DXGI_ERROR_WAIT_TIMEOUT) {
        return std::nullopt;
    }
    if (result == DXGI_ERROR_ACCESS_LOST) {
        // The screen's mode changed, or a program took it over: watched
        // again at the next call, from the screen as it is then.
        duplication_.Reset();
        last_ = Signature();
        return std::nullopt;
    }
    if (FAILED(result)) {
        *error = HResultText("AcquireNextFrame", result);
        return std::nullopt;
    }
    struct Release {
        IDXGIOutputDuplication* duplication;
        ~Release() { duplication->ReleaseFrame(); }
    } release{duplication_.Get()};

    // The first frame is the screen as it is; later ones without a time
    // only moved the pointer, which is not in the image.
    if (info.LastPresentTime.QuadPart == 0 && !last_.IsEmpty()) {
        return std::nullopt;
    }
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    result = resource.As(&texture);
    if (FAILED(result)) {
        *error = HResultText("ID3D11Texture2D", result);
        return std::nullopt;
    }
    D3D11_TEXTURE2D_DESC description{};
    texture->GetDesc(&description);
    D3D11_TEXTURE2D_DESC staging_description{};
    if (staging_) {
        staging_->GetDesc(&staging_description);
    }
    if (!staging_ || staging_description.Width != description.Width ||
        staging_description.Height != description.Height ||
        staging_description.Format != description.Format) {
        D3D11_TEXTURE2D_DESC wanted = description;
        wanted.MipLevels = 1;
        wanted.ArraySize = 1;
        wanted.SampleDesc.Count = 1;
        wanted.SampleDesc.Quality = 0;
        wanted.Usage = D3D11_USAGE_STAGING;
        wanted.BindFlags = 0;
        wanted.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        wanted.MiscFlags = 0;
        result = device_->CreateTexture2D(&wanted, nullptr, staging_.ReleaseAndGetAddressOf());
        if (FAILED(result)) {
            *error = HResultText("CreateTexture2D", result);
            return std::nullopt;
        }
    }
    context_->CopyResource(staging_.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    result = context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(result)) {
        *error = HResultText("Map", result);
        return std::nullopt;
    }
    Frame frame;
    frame.time = info.LastPresentTime.QuadPart != 0 ? info.LastPresentTime.QuadPart : Now();
    frame.signature =
        SignatureOf(static_cast<const uchar*>(mapped.pData), static_cast<int>(description.Width),
                    static_cast<int>(description.Height), static_cast<qsizetype>(mapped.RowPitch));
    context_->Unmap(staging_.Get(), 0);
    last_ = frame.signature;
    return frame;
}

bool ScreenCapture::CatchUp(QString* error)
{
    for (int i = 0; i < 1000; ++i) {
        QString failure;
        const std::optional<Frame> frame = Next(last_.IsEmpty() ? 500 : 0, &failure);
        if (!failure.isEmpty()) {
            *error = failure;
            return false;
        }
        if (!frame && duplication_) {
            return true;
        }
    }
    return true;
}

}  // namespace tsuzuku::viewer_bench
