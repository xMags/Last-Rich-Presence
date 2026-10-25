#pragma once

#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace lrp::ui
{
    // Decodes the current media's thumbnail for the Music and Home pages. Each update
    // cancels the previous decode.
    //
    // Threading: UI thread only (the decode coroutine resumes on the UI thread). Held by
    // shared_ptr so the coroutine can check liveness through a weak reference.
    class MediaThumbnailLoader : public std::enable_shared_from_this<MediaThumbnailLoader>
    {
    public:
        using ApplyImage = std::function<void(winrt::Microsoft::UI::Xaml::Media::ImageSource const&)>;
        using ClearImage = std::function<void()>;

        MediaThumbnailLoader(ApplyImage apply, ClearImage clear);

        void Update(winrt::Windows::Storage::Streams::IRandomAccessStreamReference const& thumbnail);
        void Shutdown();

    private:
        static winrt::Windows::Foundation::IAsyncAction LoadAsync(
            std::weak_ptr<MediaThumbnailLoader> weak,
            winrt::Windows::Storage::Streams::IRandomAccessStreamReference thumbnail,
            uint64_t requestId);

        [[nodiscard]] bool IsCurrent(uint64_t requestId) const noexcept;
        void CancelPending();

        ApplyImage m_apply;
        ClearImage m_clear;
        winrt::Windows::Foundation::IAsyncAction m_task{ nullptr };
        uint64_t m_requestId{ 0 };
        bool m_shutdown{ false };
    };
}
