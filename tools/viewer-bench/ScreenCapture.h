#pragma once

#include <QString>

#include <optional>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <d3d11.h>
#include <dxgi1_2.h>
#include <windows.h>
#include <wrl/client.h>

#include "ViewerBench.h"

namespace tsuzuku::viewer_bench {

// Watches a screen with Windows' Desktop Duplication: every change of the
// screen, with the time it was shown. Only each frame's Signature is kept.
class ScreenCapture {
public:
    struct Frame {
        qint64 time = 0;  // when it was shown: the performance counter's ticks
        Signature signature;
    };

    // Starts watching the screen; error says why it cannot.
    bool Open(HMONITOR monitor, QString* error);
    HMONITOR GetMonitor() const { return monitor_; }
    int GetRefreshRate() const;  // Hz; 0 when unknown

    // The next change of the screen, waiting at most timeout_ms; nothing
    // when the screen did not change (or, with error set, when watching
    // failed).
    std::optional<Frame> Next(int timeout_ms, QString* error);

    // Takes the changes waiting, so that GetLast() is the screen now.
    bool CatchUp(QString* error);
    const Signature& GetLast() const { return last_; }

private:
    bool Duplicate(QString* error);

    HMONITOR monitor_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIOutput1> output_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_;
    DXGI_OUTDUPL_DESC description_{};
    Signature last_;
};

}  // namespace tsuzuku::viewer_bench
