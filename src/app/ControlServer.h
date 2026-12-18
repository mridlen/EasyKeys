#pragma once

#include <juce_events/juce_events.h>

namespace ek
{

/** Lets another program on this computer do what the player can, such as a script or an assistant.

    Off until the player switches it on. It listens on this computer only (127.0.0.1), on a port the
    system chooses, and answers only requests that carry its key: 64 random hex digits, made anew each
    time it starts. The port and key are written to a file that only this user can read (control.json,
    beside the settings), and the file is deleted when it stops.

    Each request is one line of JSON, such as {"key": "...", "do": "status"}, and each answer one line:
    {"ok": true, ...} or {"ok": false, "error": "..."}. Requests are carried out on the message thread,
    one at a time, by the handler, exactly as if the player had done the same. tools/easykeys-control
    is a command line for it. */
class ControlServer final : private juce::Thread
{
public:
    using Handler = std::function<juce::var (const juce::var& request)>; // message thread

    ControlServer (juce::File infoFile, Handler);
    ~ControlServer() override;

    juce::Result start(); // message thread
    void stop();
    bool isRunning() const { return listener != nullptr; }
    int port() const noexcept { return boundPort; }
    const juce::File& infoFile() const noexcept { return info; }

    static juce::File defaultInfoFile();
    static constexpr int maxLine = 4 * 1024 * 1024; // a request no longer than this

private:
    void run() override;
    void serve (juce::StreamingSocket&);
    juce::String answer (const juce::String& line);
    static juce::String makeKey();
    static bool sameKey (const juce::String& a, const juce::String& b); // in a time that doesn't tell how much matched

    const juce::File info;
    const Handler handler;
    std::unique_ptr<juce::StreamingSocket> listener;
    int boundPort = 0;
    juce::String key;

    struct Alive { std::atomic<bool> yes { true }; };
    std::shared_ptr<Alive> alive = std::make_shared<Alive>(); // for requests still waiting on the message thread
};

} // namespace ek
