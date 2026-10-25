#include "media/BrowserHintParser.h"

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>

namespace
{
    using winrt::Windows::Data::Json::JsonObject;
    using winrt::Windows::Data::Json::JsonValueType;

    constexpr double kMaxTimelineSeconds = 60.0 * 60.0 * 48.0;
    constexpr double kMinPositionSeconds = -10.0;
    constexpr double kMaxConfidence = 1000.0;
    constexpr double kMaxSequence = 9e15;

    // Reads an optional string field, capping its length. A present field of the
    // wrong type is rejected instead of throwing out of the JSON accessor.
    bool ReadString(
        const JsonObject& data,
        const wchar_t* key,
        size_t maxLength,
        bool required,
        std::wstring& output,
        std::wstring& error)
    {
        output.clear();
        auto value = data.TryLookup(key);
        if (value && value.ValueType() != JsonValueType::Null)
        {
            if (value.ValueType() != JsonValueType::String)
            {
                error = std::wstring(L"invalid-") + key;
                return false;
            }

            output = std::wstring(value.GetString().c_str());
        }

        if (required && output.empty())
        {
            error = std::wstring(L"missing-") + key;
            return false;
        }

        if (output.size() > maxLength)
            output.resize(maxLength);

        return true;
    }

    bool ReadNumber(const JsonObject& data, const wchar_t* key, double& output, std::wstring& error)
    {
        output = 0.0;
        auto value = data.TryLookup(key);
        if (!value || value.ValueType() == JsonValueType::Null)
            return true;

        if (value.ValueType() != JsonValueType::Number)
        {
            error = std::wstring(L"invalid-") + key;
            return false;
        }

        output = value.GetNumber();
        return true;
    }

    bool ReadBoolean(const JsonObject& data, const wchar_t* key, bool& output, std::wstring& error)
    {
        output = false;
        auto value = data.TryLookup(key);
        if (!value || value.ValueType() == JsonValueType::Null)
            return true;

        if (value.ValueType() != JsonValueType::Boolean)
        {
            error = std::wstring(L"invalid-") + key;
            return false;
        }

        output = value.GetBoolean();
        return true;
    }

    bool ParseUnchecked(const std::string& body, lrp::media::BrowserHintMessage& messageOut, std::wstring& error)
    {
        JsonObject root{ nullptr };
        if (!JsonObject::TryParse(winrt::to_hstring(body), root) || !root)
        {
            error = L"invalid-json";
            return false;
        }

        auto sourceValue = root.TryLookup(L"source");
        if (sourceValue && sourceValue.ValueType() == JsonValueType::String &&
            !sourceValue.GetString().empty() && sourceValue.GetString() != L"lrp-browser-extension")
        {
            error = L"invalid-source";
            return false;
        }

        double schemaVersion = 1.0;
        auto schemaValue = root.TryLookup(L"schemaVersion");
        if (schemaValue && schemaValue.ValueType() != JsonValueType::Null)
            schemaVersion = schemaValue.ValueType() == JsonValueType::Number ? schemaValue.GetNumber() : -1.0;
        if (!(schemaVersion >= 1.0 && schemaVersion <= 1.0))
        {
            error = L"unsupported-schema-version";
            return false;
        }

        auto kindValue = root.TryLookup(L"kind");
        std::wstring kind = (kindValue && kindValue.ValueType() == JsonValueType::String)
            ? std::wstring(kindValue.GetString().c_str())
            : std::wstring{};

        if (kind == L"clear")
        {
            messageOut = {};
            messageOut.isClear = true;
            return true;
        }

        if (kind != L"hint")
        {
            error = L"invalid-kind";
            return false;
        }

        auto dataValue = root.TryLookup(L"data");
        if (!dataValue || dataValue.ValueType() != JsonValueType::Object)
        {
            error = L"missing-data";
            return false;
        }

        auto data = dataValue.GetObject();
        lrp::media::BrowserHint hint;
        if (!ReadString(data, L"service", 64, true, hint.service, error)) return false;
        if (!ReadString(data, L"siteKey", 64, false, hint.siteKey, error)) return false;
        if (!ReadString(data, L"pageHost", 128, false, hint.pageHost, error)) return false;
        if (!ReadString(data, L"mediaKind", 24, false, hint.mediaKind, error)) return false;
        if (!ReadString(data, L"title", 256, false, hint.title, error)) return false;
        if (!ReadString(data, L"artist", 256, false, hint.artist, error)) return false;
        if (!ReadString(data, L"album", 256, false, hint.album, error)) return false;
        if (!ReadString(data, L"rule", 128, false, hint.rule, error)) return false;
        if (!ReadBoolean(data, L"isPlaying", hint.isPlaying, error)) return false;

        double position = 0.0;
        double duration = 0.0;
        double confidence = 0.0;
        double sequence = 0.0;
        if (!ReadNumber(data, L"positionSeconds", position, error)) return false;
        if (!ReadNumber(data, L"durationSeconds", duration, error)) return false;
        if (!ReadNumber(data, L"confidence", confidence, error)) return false;
        if (!ReadNumber(data, L"sequence", sequence, error)) return false;

        // NaN fails every comparison below, so it is rejected by the !(in range) form.
        if (!(position >= kMinPositionSeconds && position <= kMaxTimelineSeconds))
        {
            error = L"invalid-position";
            return false;
        }
        if (!(duration >= 0.0 && duration <= kMaxTimelineSeconds))
        {
            error = L"invalid-duration";
            return false;
        }
        if (!(confidence >= 0.0 && confidence <= kMaxConfidence))
        {
            error = L"invalid-confidence";
            return false;
        }
        if (!(sequence >= 0.0 && sequence <= kMaxSequence))
        {
            error = L"invalid-sequence";
            return false;
        }

        hint.positionSeconds = static_cast<int>(position);
        hint.durationSeconds = static_cast<int>(duration);
        hint.confidence = static_cast<int>(confidence);
        hint.sequence = static_cast<int64_t>(sequence);

        messageOut = {};
        messageOut.hint = std::move(hint);
        return true;
    }
}

namespace lrp::media
{
    bool TryParseBrowserHintPayload(const std::string& body, BrowserHintMessage& messageOut, std::wstring& errorOut)
    {
        errorOut.clear();
        try
        {
            return ParseUnchecked(body, messageOut, errorOut);
        }
        catch (...)
        {
            // Malformed UTF-8 or an unexpected WinRT failure must not escape onto the pipe thread.
            errorOut = L"invalid-payload";
            return false;
        }
    }
}
