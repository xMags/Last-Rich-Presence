#include "pch.h"
#include "media/BrowserHintPipeServer.h"

#include "BrowserNativeMessaging.h"

#include <algorithm>
#include <limits>

namespace
{
    constexpr DWORD kPipeReadTimeoutMs = 3500;
    constexpr DWORD kPipePollIntervalMs = 20;

    bool TryReadExactPipeBytesWithTimeout(
        HANDLE pipe,
        HANDLE stopEvent,
        void* buffer,
        size_t bytesToRead,
        DWORD timeoutMs,
        std::wstring& errorOut)
    {
        auto* destination = static_cast<unsigned char*>(buffer);
        size_t bytesRemaining = bytesToRead;
        const auto deadline = GetTickCount64() + timeoutMs;

        while (bytesRemaining > 0)
        {
            if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0)
            {
                errorOut = L"server-stopping";
                return false;
            }

            DWORD bytesRead = 0;
            const auto chunkSize = static_cast<DWORD>((std::min)(
                bytesRemaining,
                static_cast<size_t>((std::numeric_limits<DWORD>::max)())));
            if (ReadFile(pipe, destination, chunkSize, &bytesRead, nullptr))
            {
                if (bytesRead == 0)
                {
                    errorOut = L"pipe-client-disconnected";
                    return false;
                }

                destination += bytesRead;
                bytesRemaining -= bytesRead;
                continue;
            }

            const auto lastError = GetLastError();
            if (lastError == ERROR_MORE_DATA && bytesRead > 0)
            {
                destination += bytesRead;
                bytesRemaining -= bytesRead;
                continue;
            }

            if (lastError == ERROR_NO_DATA)
            {
                if (GetTickCount64() >= deadline)
                {
                    errorOut = L"pipe-read-timeout";
                    return false;
                }

                if (WaitForSingleObject(stopEvent, kPipePollIntervalMs) == WAIT_OBJECT_0)
                {
                    errorOut = L"server-stopping";
                    return false;
                }

                continue;
            }

            if (lastError == ERROR_BROKEN_PIPE || lastError == ERROR_PIPE_NOT_CONNECTED)
            {
                errorOut = L"pipe-client-disconnected";
                return false;
            }

            errorOut = L"pipe-read-failed";
            return false;
        }

        errorOut.clear();
        return true;
    }

    bool TryReadPipePayloadWithTimeout(
        HANDLE pipe,
        HANDLE stopEvent,
        size_t maxBytes,
        std::string& payloadOut,
        std::wstring& errorOut)
    {
        uint32_t payloadLength = 0;
        if (!TryReadExactPipeBytesWithTimeout(pipe, stopEvent, &payloadLength, sizeof(payloadLength), kPipeReadTimeoutMs, errorOut))
            return false;

        if (payloadLength > maxBytes)
        {
            errorOut = L"payload-too-large";
            return false;
        }

        payloadOut.assign(payloadLength, '\0');
        if (payloadLength == 0)
        {
            errorOut.clear();
            return true;
        }

        return TryReadExactPipeBytesWithTimeout(pipe, stopEvent, payloadOut.data(), payloadLength, kPipeReadTimeoutMs, errorOut);
    }

    bool IsTrustedPipeClient(HANDLE pipe, std::wstring& errorOut)
    {
        DWORD clientProcessId = 0;
        if (!GetNamedPipeClientProcessId(pipe, &clientProcessId) || clientProcessId == 0)
        {
            errorOut = L"pipe-client-unidentified";
            return false;
        }

        return lrp::browser::TryValidateBrowserNativeHostClientProcess(clientProcessId, &errorOut);
    }

    // Error codes are fixed ASCII identifiers produced by this module and the
    // parser, so they need no JSON escaping.
    std::string BuildBridgeResponse(bool ok, std::wstring_view error = {})
    {
        if (ok)
            return "{\"ok\":true}";

        auto errorUtf8 = winrt::to_string(std::wstring(error.empty() ? L"bridge-failed" : error));
        return std::string("{\"ok\":false,\"error\":\"") + errorUtf8 + "\"}";
    }

    // Opening and closing a client handle unblocks a ConnectNamedPipe wait so the
    // worker can observe the stop event.
    void WakePipeServer()
    {
        HANDLE pipe = CreateFileW(
            lrp::browser::kBrowserHintPipeName,
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr);
        if (pipe != INVALID_HANDLE_VALUE)
            CloseHandle(pipe);
    }
}

namespace lrp::media
{
    BrowserHintPipeServer::~BrowserHintPipeServer()
    {
        Stop();
    }

    void BrowserHintPipeServer::Start(MessageSink sink)
    {
        std::lock_guard lock(m_mutex);
        if (m_started || m_binding || !sink)
            return;

        auto stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stopEvent)
            return;

        try
        {
            m_stopEvent = stopEvent;
            m_binding = true;
            m_worker = std::thread([this, stopEvent, sink = std::move(sink)]()
            {
                WorkerLoop(stopEvent, sink);
            });
        }
        catch (...)
        {
            CloseHandle(stopEvent);
            m_stopEvent = nullptr;
            m_started = false;
            m_binding = false;
        }
    }

    void BrowserHintPipeServer::Stop()
    {
        std::thread worker;
        HANDLE stopEvent = nullptr;

        {
            std::lock_guard lock(m_mutex);
            stopEvent = m_stopEvent;
            if (stopEvent)
                SetEvent(stopEvent);

            worker = std::move(m_worker);
            m_stopEvent = nullptr;
            m_binding = false;
        }

        if (stopEvent)
            WakePipeServer();

        if (worker.joinable())
            worker.join();

        if (stopEvent)
            CloseHandle(stopEvent);

        std::lock_guard lock(m_mutex);
        m_started = false;
        m_binding = false;
    }

    BrowserHintPipeServer::Status BrowserHintPipeServer::GetStatus() const
    {
        std::lock_guard lock(m_mutex);
        return { m_started, m_binding };
    }

    void BrowserHintPipeServer::WorkerLoop(HANDLE stopEvent, const MessageSink& sink)
    {
        {
            std::lock_guard lock(m_mutex);
            m_started = true;
            m_binding = false;
        }

        for (;;)
        {
            if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0)
                break;

            std::wstring pipeError;
            HANDLE pipe = lrp::browser::CreateBrowserHintPipeServerHandle(
                PIPE_ACCESS_DUPLEX,
                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                &pipeError);
            if (pipe == INVALID_HANDLE_VALUE)
                break;

            const BOOL connected = ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
            if (!connected)
            {
                CloseHandle(pipe);
                if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0)
                    break;
                continue;
            }

            DWORD pipeMode = PIPE_READMODE_MESSAGE | PIPE_NOWAIT;
            if (!SetNamedPipeHandleState(pipe, &pipeMode, nullptr, nullptr))
            {
                CloseHandle(pipe);
                if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0)
                    break;
                continue;
            }

            if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0)
            {
                DisconnectNamedPipe(pipe);
                CloseHandle(pipe);
                break;
            }

            try
            {
                ServeClient(pipe, stopEvent, sink);
            }
            catch (...)
            {
                // A failing client must never take the worker (and the process) down.
            }

            // Ensure the native-host client can read the full response before the
            // server tears down this one-shot pipe instance.
            FlushFileBuffers(pipe);
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
        }

        std::lock_guard lock(m_mutex);
        m_started = false;
        m_binding = false;
    }

    void BrowserHintPipeServer::ServeClient(HANDLE pipe, HANDLE stopEvent, const MessageSink& sink)
    {
        std::wstring writeError;

        std::wstring trustError;
        if (!IsTrustedPipeClient(pipe, trustError))
        {
            lrp::browser::TryWriteLengthPrefixedMessage(pipe, BuildBridgeResponse(false, trustError), writeError);
            return;
        }

        std::string request;
        std::wstring readError;
        if (!TryReadPipePayloadWithTimeout(pipe, stopEvent, lrp::browser::kMaxBrowserNativeMessageBytes, request, readError))
        {
            if (readError == L"server-stopping")
                return;

            lrp::browser::TryWriteLengthPrefixedMessage(pipe, BuildBridgeResponse(false, readError), writeError);
            return;
        }

        std::wstring sinkError;
        const bool accepted = sink(request, sinkError);
        const auto response = accepted
            ? BuildBridgeResponse(true)
            : BuildBridgeResponse(false, sinkError.empty() ? L"invalid-payload" : sinkError);

        lrp::browser::TryWriteLengthPrefixedMessage(pipe, response, writeError);
    }
}
