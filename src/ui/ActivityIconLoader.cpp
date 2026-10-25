#include "pch.h"
#include "ActivityIconLoader.h"

#include "TextUtilities.h"

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Storage.h>

namespace
{
    using winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage;

    std::wstring BuildCacheKey(const lrp::ui::ActivityIconRequest& request)
    {
        if (!request.processPath.empty())
        {
            auto key = L"procpath|" + lrp::ToLowerCopy(request.processPath);
            if (!request.curatedPath.empty())
                key += L"|backup|" + lrp::ToLowerCopy(request.curatedPath);
            return key;
        }

        if (!request.curatedPath.empty())
            return L"backup|" + lrp::ToLowerCopy(request.curatedPath);
        if (!request.processName.empty())
            return L"procname|" + lrp::ToLowerCopy(request.processName);
        return L"fallback";
    }
}

namespace lrp::ui
{
    ActivityIconLoader::ActivityIconLoader(ApplyIcon apply, ClearIcon clear)
        : m_apply(std::move(apply))
        , m_clear(std::move(clear))
    {
    }

    void ActivityIconLoader::Update(const ActivityIconRequest& request)
    {
        if (m_shutdown)
            return;

        if (!request.active)
        {
            CancelPending();
            m_cacheKey.clear();
            m_clear();
            return;
        }

        auto cacheKey = BuildCacheKey(request);
        if (cacheKey == m_cacheKey)
            return;

        CancelPending();
        m_cacheKey = cacheKey;
        m_clear();
        m_task = LoadAsync(weak_from_this(), request, std::move(cacheKey), ++m_requestId);
    }

    void ActivityIconLoader::Shutdown()
    {
        m_shutdown = true;
        CancelPending();
    }

    bool ActivityIconLoader::IsCurrent(uint64_t requestId) const noexcept
    {
        return !m_shutdown && m_requestId == requestId;
    }

    void ActivityIconLoader::CancelPending()
    {
        if (m_task)
        {
            m_task.Cancel();
            m_task = nullptr;
        }
    }

    winrt::Windows::Foundation::IAsyncAction ActivityIconLoader::LoadAsync(
        std::weak_ptr<ActivityIconLoader> weak,
        ActivityIconRequest request,
        std::wstring cacheKey,
        uint64_t requestId)
    {
        auto cancellation = co_await winrt::get_cancellation_token();
        cancellation.enable_propagation();

        auto isStale = [&weak, requestId]()
        {
            auto self = weak.lock();
            return !self || !self->IsCurrent(requestId);
        };

        if (isStale())
            co_return;

        BitmapImage resolvedImage{ nullptr };

        // Primary source: the running executable's own icon.
        if (!request.processPath.empty())
        {
            try
            {
                auto processFile = co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(request.processPath);
                if (isStale())
                    co_return;

                auto processThumb = co_await processFile.GetThumbnailAsync(
                    winrt::Windows::Storage::FileProperties::ThumbnailMode::SingleItem,
                    128,
                    winrt::Windows::Storage::FileProperties::ThumbnailOptions::UseCurrentScale);
                if (isStale())
                    co_return;

                winrt::Windows::Storage::Streams::IRandomAccessStreamWithContentType processStream = processThumb;
                if (processStream)
                {
                    BitmapImage candidate;
                    co_await candidate.SetSourceAsync(processStream);
                    if (isStale())
                        co_return;
                    resolvedImage = candidate;
                }
            }
            catch (winrt::hresult_canceled const&)
            {
                co_return;
            }
            catch (...)
            {
            }
        }

        // Backup source: the bundled logo file.
        if (!resolvedImage && !request.curatedPath.empty())
        {
            try
            {
                auto curatedFile = co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(request.curatedPath);
                if (isStale())
                    co_return;

                auto curatedStream = co_await curatedFile.OpenReadAsync();
                if (isStale())
                    co_return;

                if (curatedStream)
                {
                    BitmapImage candidate;
                    co_await candidate.SetSourceAsync(curatedStream);
                    if (isStale())
                        co_return;
                    resolvedImage = candidate;
                }
            }
            catch (winrt::hresult_canceled const&)
            {
                co_return;
            }
            catch (...)
            {
            }
        }

        auto self = weak.lock();
        if (!self || !self->IsCurrent(requestId))
            co_return;

        if (!resolvedImage)
        {
            self->m_clear();
            co_return;
        }

        if (self->m_cacheKey != cacheKey)
            co_return;

        self->m_apply(resolvedImage);
    }
}
