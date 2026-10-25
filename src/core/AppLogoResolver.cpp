#include "pch.h"
#include "AppLogoResolver.h"

#include "TextUtilities.h"

#include <cstdlib>
#include <filesystem>
#include <string_view>
#include <vector>

namespace
{
    std::wstring StripExeSuffix(std::wstring value)
    {
        auto lower = lrp::ToLowerCopy(value);
        if (lower.size() > 4 && lower.rfind(L".exe") == (lower.size() - 4))
            value.resize(value.size() - 4);
        return value;
    }

    std::wstring CanonicalCreativeLogoKeyForAppKey(const std::wstring& appKey)
    {
        if (appKey == L"PHXS") return L"photoshop";
        if (appKey == L"ILST") return L"illustrator";
        if (appKey == L"XD") return L"xd";
        if (appKey == L"BRDG") return L"bridge";
        if (appKey == L"CHAN") return L"characteranimator";
        if (appKey == L"FRSC") return L"fresco";
        if (appKey == L"DIMN") return L"dimension";
        if (appKey == L"SBPT") return L"substancepainter";
        if (appKey == L"SBDG") return L"substancedesigner";
        if (appKey == L"SBSM") return L"substancesampler";
        if (appKey == L"SBST") return L"substancestager";
        if (appKey == L"SBMD") return L"substancemodeler";
        if (appKey == L"PPRO") return L"premiere";
        if (appKey == L"AEFT") return L"aftereffects";
        if (appKey == L"IDSN") return L"indesign";
        if (appKey == L"AICY") return L"incopy";
        if (appKey == L"AUDT") return L"audition";
        if (appKey == L"DRWV") return L"dreamweaver";
        if (appKey == L"FLPR") return L"animate";
        if (appKey == L"LTRM") return L"lightroom";
        if (appKey == L"LTRC") return L"lightroomclassic";
        if (appKey == L"ACRO") return L"acrobat";
        if (appKey == L"AME") return L"mediaencoder";
        return {};
    }

    std::wstring NormalizeLogoName(std::wstring value)
    {
        value = lrp::ToLowerCopy(lrp::TrimCopy(std::move(value)));
        std::wstring out;
        out.reserve(value.size());
        for (wchar_t ch : value)
        {
            if ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9'))
                out.push_back(ch);
        }
        return out;
    }

    std::vector<std::wstring> BuildCreativeLogoNameCandidates(const CreativeActivityInfo& info)
    {
        std::vector<std::wstring> names;
        auto pushUnique = [&](const std::wstring& raw)
        {
            auto normalized = NormalizeLogoName(raw);
            if (normalized.empty())
                return;

            for (const auto& existing : names)
            {
                if (existing == normalized)
                    return;
            }
            names.push_back(std::move(normalized));
        };

        pushUnique(CanonicalCreativeLogoKeyForAppKey(info.appKey));
        pushUnique(info.appKey);

        auto appName = lrp::ToLowerCopy(info.appName);
        if (appName.rfind(L"adobe ", 0) == 0)
            appName = appName.substr(6);
        pushUnique(appName);

        pushUnique(info.processName);
        pushUnique(StripExeSuffix(info.processName));
        return names;
    }

    std::wstring GetExecutableDirectoryPath()
    {
        wchar_t exePath[MAX_PATH]{};
        auto len = GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(std::size(exePath)));
        if (len == 0 || len >= std::size(exePath))
            return {};

        try
        {
            return std::filesystem::path(exePath).parent_path().wstring();
        }
        catch (...)
        {
            return {};
        }
    }

    std::wstring CanonicalProductiveLogoKeyForAppKey(const std::wstring& appKey)
    {
        if (appKey == L"WORD") return L"word";
        if (appKey == L"XCEL") return L"excel";
        if (appKey == L"PPT") return L"powerpoint";
        if (appKey == L"ONEN") return L"onenote";
        if (appKey == L"ACCS") return L"access";
        if (appKey == L"PUBR") return L"publisher";
        if (appKey == L"VISI") return L"visio";
        if (appKey == L"PROJ") return L"project";
        return {};
    }

    std::vector<std::wstring> BuildProductiveLogoNameCandidates(const ProductiveActivityInfo& info)
    {
        std::vector<std::wstring> names;
        auto pushUnique = [&](const std::wstring& raw)
        {
            auto normalized = NormalizeLogoName(raw);
            if (normalized.empty())
                return;

            for (const auto& existing : names)
            {
                if (existing == normalized)
                    return;
            }

            names.push_back(std::move(normalized));
        };

        pushUnique(CanonicalProductiveLogoKeyForAppKey(info.appKey));
        pushUnique(info.appKey);

        auto appName = lrp::ToLowerCopy(info.appName);
        if (appName.rfind(L"microsoft ", 0) == 0)
            appName = appName.substr(10);
        pushUnique(appName);

        pushUnique(info.processName);
        pushUnique(StripExeSuffix(info.processName));
        return names;
    }
}

namespace lrp::logos
{
    std::wstring TryFindCuratedCreativeLogoPath(const CreativeActivityInfo& info)
    {
        auto exeDir = GetExecutableDirectoryPath();
        if (exeDir.empty())
            return {};

        std::vector<std::filesystem::path> baseDirs
        {
            std::filesystem::path(exeDir) / L"Assets" / L"CreativeLogos",
            std::filesystem::path(exeDir) / L"Assets" / L"creative-logos",
            std::filesystem::path(exeDir) / L"Assets" / L"creative-icons"
        };

        auto names = BuildCreativeLogoNameCandidates(info);
        if (names.empty())
            return {};

        static constexpr std::wstring_view exts[] = { L".png", L".jpg", L".jpeg", L".webp" };

        for (const auto& dir : baseDirs)
        {
            std::error_code ec;
            if (!std::filesystem::exists(dir, ec) || ec)
                continue;

            for (const auto& name : names)
            {
                for (const auto& ext : exts)
                {
                    auto candidate = dir / (name + std::wstring(ext));
                    std::error_code fileEc;
                    if (std::filesystem::exists(candidate, fileEc) && !fileEc)
                        return candidate.wstring();
                }
            }
        }

        return {};
    }

    std::wstring TryFindCuratedProductiveLogoPath(const ProductiveActivityInfo& info)
    {
        auto exeDir = GetExecutableDirectoryPath();
        std::vector<std::filesystem::path> baseDirs;
        if (!exeDir.empty())
        {
            baseDirs.push_back(std::filesystem::path(exeDir) / L"Assets" / L"ProductiveLogos");
            baseDirs.push_back(std::filesystem::path(exeDir) / L"Assets" / L"productive-logos");
            baseDirs.push_back(std::filesystem::path(exeDir) / L"Assets" / L"productive-icons");
        }

        // External backup set provided by user. System process icon remains the primary source.
        wchar_t* userProfileRaw = nullptr;
        size_t userProfileLen = 0;
        if (_wdupenv_s(&userProfileRaw, &userProfileLen, L"USERPROFILE") == 0 &&
            userProfileRaw && userProfileRaw[0] != L'\0')
        {
            auto userProfilePath = std::filesystem::path(userProfileRaw);
            baseDirs.push_back(userProfilePath / L"Downloads" / L"MS office logos");
            baseDirs.push_back(userProfilePath / L"Downloads" / L"MS Office Logos");
        }
        if (userProfileRaw)
            std::free(userProfileRaw);

        auto names = BuildProductiveLogoNameCandidates(info);
        if (names.empty())
            return {};

        static constexpr std::wstring_view exts[] = { L".png", L".jpg", L".jpeg", L".webp" };

        for (const auto& dir : baseDirs)
        {
            std::error_code ec;
            if (!std::filesystem::exists(dir, ec) || ec)
                continue;

            for (const auto& name : names)
            {
                for (const auto& ext : exts)
                {
                    auto candidate = dir / (name + std::wstring(ext));
                    std::error_code fileEc;
                    if (std::filesystem::exists(candidate, fileEc) && !fileEc)
                        return candidate.wstring();
                }
            }
        }

        return {};
    }
}
