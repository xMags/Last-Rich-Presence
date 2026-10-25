#pragma once

#include "media/BrowserHint.h"

#include <string>

namespace lrp::media
{
    // Decodes one browser-extension payload (UTF-8 JSON, schema version 1).
    // The payload crosses a process boundary, so every field is validated and
    // length-capped here. Returns false with a short machine-readable error
    // (e.g. "invalid-json", "missing-service") when the payload is rejected.
    // Never throws.
    [[nodiscard]] bool TryParseBrowserHintPayload(
        const std::string& body,
        BrowserHintMessage& messageOut,
        std::wstring& errorOut);
}
