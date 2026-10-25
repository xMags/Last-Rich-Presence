#pragma once

#include <functional>
#include <string>

namespace lrp
{
    // Runs a task on the UI thread. The implementation provided by the window drops
    // tasks once shutdown has begun, so a posted task never runs against a destroyed owner.
    using UiTask = std::function<void()>;
    using UiPoster = std::function<void(UiTask)>;

    // Appends a line to the in-app diagnostics log: level ("INFO", "WARN", "ERROR"),
    // component (e.g. "media"), message. UI thread only.
    using DiagnosticLogger = std::function<void(const std::wstring& level, const std::wstring& component, const std::wstring& message)>;
}
