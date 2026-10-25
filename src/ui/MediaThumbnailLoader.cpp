#include "pch.h"
#include "MediaThumbnailLoader.h"

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>

namespace lrp::ui
{
    MediaThumbnailLoader::MediaThumbnailLoader(ApplyImage apply, ClearImage clear)
        : m_apply(std::move(apply))
        , m_clear(std::move(clear))
    {
    }

    void MediaThumbnailLoader::Update(winrt::Windows::Storage::Streams::IRandomAccessStreamReference const& thumbnail)
    {
        if (m_shutdown)
            return;

        CancelPending();
        const auto requestId = ++m_requestId;

        if (!thumbnail)
        {
            m_clear();
            return;
        }

        m_task = LoadAsync(weak_from_this(), thumbnail, requestId);
    }

    void MediaThumbnailLoader::Shutdown()
    {
        m_shutdown = true;
        CancelPending();
    }

    bool MediaThumbnailLoader::IsCurrent(uint64_t requestId) const noexcept
    {
        return !m_shutdown && m_requestId == requestId;
    }

    void MediaThumbnailLoader::CancelPending()
    {
        if (m_task)
        {
            m_task.Cancel();
            m_task = nullptr;
        }
    }

    winrt::Windows::Foundation::IAsyncAction MediaThumbnailLoader::LoadAsync(
        std::weak_ptr<MediaThumbnailLoader> weak,
        winrt::Windows::Storage::Streams::IRandomAccessStreamReference thumbnail,
        uint64_t requestId)
    {
        auto cancellation = co_await winrt::get_cancellation_token();
        cancellation.enable_propagation();

        // Only the newest request may touch the pages: a cancelled older decode must not
        // clear (or overwrite) the image a newer one already set.
        auto isLive = [&weak, requestId]()
        {
            auto self = weak.lock();
            return self && self->IsCurrent(requestId);
        };

        try
        {
            if (!isLive())
                co_return;

            auto stream = co_await thumbnail.OpenReadAsync();
            if (!isLive())
                co_return;

            winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap;
            co_await bitmap.SetSourceAsync(stream);

            if (auto self = weak.lock(); self && self->IsCurrent(requestId))
                self->m_apply(bitmap);
        }
        catch (...)
        {
            // Cancelled or undecodable: show the placeholder instead of a stale image.
            if (auto self = weak.lock(); self && self->IsCurrent(requestId))
                self->m_clear();
        }
    }
}
