#pragma once

#include <chrono>
#include <string>

#include <winrt/Windows.Storage.Streams.h>

// Snapshot of one media session as the rest of the app sees it. Produced by
// MediaDetector from Windows media sessions and refined by the browser-hint
// merge before it reaches the UI and the Discord presence builder.
struct MediaInfo
{
    std::wstring title;
    std::wstring artist;
    std::wstring albumTitle;
    std::wstring sourceName;        // raw source app id, e.g. "Spotify.exe", "Chrome"
    std::wstring sourceDisplayName; // e.g. "Spotify", "YouTube Music"
    std::wstring detectedService;   // service picked by scoring rules
    std::wstring detectionReason;   // winning rule id/name
    int detectionScore = 0;
    bool isPlaying = false;
    std::chrono::seconds position{ 0 };
    std::chrono::seconds duration{ 0 };
    std::chrono::system_clock::time_point startTime;
    winrt::Windows::Storage::Streams::IRandomAccessStreamReference thumbnail{ nullptr };
};
