#pragma once

#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace lrp::ui
{
    struct ActivityIconRequest
    {
        bool active{ false };
        std::wstring processPath;  // primary: the running executable's own icon
        std::wstring processName;
        std::wstring curatedPath;  // backup: bundled logo file
    };

    // Loads the icon for the app a lane detected and hands it to the page(s). Repeated
    // requests for the same app are ignored; a newer request cancels an older one so a
    // slow load can never overwrite a newer icon.
    //
    // Threading: UI thread only (the load coroutine resumes on the UI thread). Held by
    // shared_ptr so the coroutine can check liveness through a weak reference.
    class ActivityIconLoader : public std::enable_shared_from_this<ActivityIconLoader>
    {
    public:
        using ApplyIcon = std::function<void(winrt::Microsoft::UI::Xaml::Media::ImageSource const&)>;
        using ClearIcon = std::function<void()>;

        ActivityIconLoader(ApplyIcon apply, ClearIcon clear);

        void Update(const ActivityIconRequest& request);
        void Shutdown();

    private:
        static winrt::Windows::Foundation::IAsyncAction LoadAsync(
            std::weak_ptr<ActivityIconLoader> weak,
            ActivityIconRequest request,
            std::wstring cacheKey,
            uint64_t requestId);

        [[nodiscard]] bool IsCurrent(uint64_t requestId) const noexcept;
        void CancelPending();

        ApplyIcon m_apply;
        ClearIcon m_clear;
        winrt::Windows::Foundation::IAsyncAction m_task{ nullptr };
        std::wstring m_cacheKey;
        uint64_t m_requestId{ 0 };
        bool m_shutdown{ false };
    };
}
