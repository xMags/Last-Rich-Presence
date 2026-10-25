#pragma once

#include <windows.h>

#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace lrp::media
{
    // Local named-pipe endpoint that the browser native-messaging host (this same
    // executable, launched by Chrome/Edge) connects to for each hint it forwards.
    //
    // One client is served at a time; each connection carries one length-prefixed
    // request and gets one length-prefixed JSON reply. Clients that are not the
    // trusted native host are rejected before any payload is read.
    //
    // Threading: Start/Stop/GetStatus are called from the UI thread. The sink runs on
    // the server's worker thread and must be thread-safe. Stop() joins the worker, so
    // the sink is never invoked after Stop() returns.
    class BrowserHintPipeServer
    {
    public:
        // Returns true when the payload was accepted; otherwise fills a short error code.
        using MessageSink = std::function<bool(const std::string& payload, std::wstring& error)>;

        struct Status
        {
            bool started{ false };
            bool binding{ false };
        };

        BrowserHintPipeServer() = default;
        ~BrowserHintPipeServer();

        BrowserHintPipeServer(const BrowserHintPipeServer&) = delete;
        BrowserHintPipeServer& operator=(const BrowserHintPipeServer&) = delete;

        void Start(MessageSink sink);
        void Stop();
        [[nodiscard]] Status GetStatus() const;

    private:
        void WorkerLoop(HANDLE stopEvent, const MessageSink& sink);
        void ServeClient(HANDLE pipe, HANDLE stopEvent, const MessageSink& sink);

        mutable std::mutex m_mutex;
        std::thread m_worker;
        HANDLE m_stopEvent{ nullptr };
        bool m_started{ false };
        bool m_binding{ false };
    };
}
