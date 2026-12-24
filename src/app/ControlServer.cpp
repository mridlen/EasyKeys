#include "ControlServer.h"
#include "Folders.h"
#include <random>

#if ! JUCE_WINDOWS
 #include <csignal>
 #include <fcntl.h>
 #include <sys/socket.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace ek
{

ControlServer::ControlServer (juce::File f, Handler h) : juce::Thread ("EasyKeys control"), info (std::move (f)), handler (std::move (h)) {}

ControlServer::~ControlServer() { stop(); }

juce::File ControlServer::defaultInfoFile() { return settingsOptions().getDefaultFile().getSiblingFile ("control.json"); }

juce::String ControlServer::makeKey()
{
    std::random_device random; // the system's own source, fit for secrets
    juce::String hex;
    for (int i = 0; i < 8; ++i) hex << juce::String::toHexString ((juce::int64) random() & 0xffffffff).paddedLeft ('0', 8);
    return hex;
}

bool ControlServer::sameKey (const juce::String& a, const juce::String& b)
{
    const auto x = a.toStdString(), y = b.toStdString();
    if (x.size() != y.size() || x.empty()) return false;
    unsigned char differs = 0;
    for (size_t i = 0; i < x.size(); ++i) differs |= (unsigned char) (x[i] ^ y[i]);
    return differs == 0;
}

/** Writes it so that only this user can read it, from the moment it exists. */
static bool writePrivately (const juce::File& file, const juce::String& text)
{
    if (file.getParentDirectory().createDirectory().failed()) return false;
    file.deleteFile();
   #if JUCE_WINDOWS
    return file.replaceWithText (text); // a profile's folders are the user's own
   #else
    const auto fd = ::open (file.getFullPathName().toRawUTF8(), O_CREAT | O_EXCL | O_WRONLY, S_IRUSR | S_IWUSR);
    if (fd < 0) return false;
    const auto bytes = text.toStdString();
    const auto written = ::write (fd, bytes.data(), bytes.size());
    ::close (fd);
    return written == (decltype (written)) bytes.size();
   #endif
}

juce::Result ControlServer::start()
{
    if (isRunning()) return juce::Result::ok();
    auto socket = std::make_unique<juce::StreamingSocket>();
    if (! socket->createListener (0, "127.0.0.1")) // this computer only, on a free port
        return juce::Result::fail ("Could not open a port for other programs");
    boundPort = socket->getBoundPort();
    key = makeKey();
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("port", boundPort);
    o->setProperty ("key", key);
    o->setProperty ("host", "127.0.0.1");
    if (! writePrivately (info, juce::JSON::toString (juce::var (o.get())) + "\n"))
    {
        boundPort = 0;
        return juce::Result::fail ("Could not write " + info.getFullPathName());
    }
    listener = std::move (socket);
    alive = std::make_shared<Alive>();
    startThread();
    return juce::Result::ok();
}

void ControlServer::stop()
{
    alive->yes = false; // what is still waiting to be done is not done
    signalThreadShouldExit();
    stopThread (5000);
    if (listener != nullptr) listener->close();
    listener = nullptr;
    if (boundPort != 0) info.deleteFile();
    boundPort = 0;
    key = {};
}

/** On a Mac, writing to somebody who has hung up signals the whole program and not only the thread, so there the socket
    itself has to be told not to. False if they are gone already. */
static bool failsQuietly ([[maybe_unused]] const juce::StreamingSocket& s)
{
   #ifdef SO_NOSIGPIPE
    const int on = 1;
    return setsockopt (s.getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof (on)) == 0;
   #else
    return true;
   #endif
}

void ControlServer::run()
{
   #if ! JUCE_WINDOWS
    // Whoever hangs up before the answer is written: that write fails, rather than ending the whole program
    sigset_t broken;
    sigemptyset (&broken);
    sigaddset (&broken, SIGPIPE);
    pthread_sigmask (SIG_BLOCK, &broken, nullptr);
   #endif
    while (! threadShouldExit())
    {
        if (listener->waitUntilReady (true, 200) != 1) continue;
        const std::unique_ptr<juce::StreamingSocket> client (listener->waitForNextConnection());
        if (client != nullptr && failsQuietly (*client)) serve (*client);
    }
}

void ControlServer::serve (juce::StreamingSocket& client)
{
    std::string pending;
    int idle = 0;
    char buffer[16384];
    while (! threadShouldExit())
    {
        const auto ready = client.waitUntilReady (true, 200);
        if (ready < 0) return;
        if (ready == 0)
        {
            if ((idle += 200) > 120000) return; // two minutes without a word
            continue;
        }
        idle = 0;
        const auto got = client.read (buffer, (int) sizeof (buffer), false);
        if (got <= 0) return;
        pending.append (buffer, (size_t) got);
        if (pending.size() > (size_t) maxLine)
        {
            const auto no = std::string ("{\"ok\":false,\"error\":\"That request is too long\"}\n");
            client.write (no.data(), (int) no.size());
            return;
        }
        for (auto end = pending.find ('\n'); end != std::string::npos; end = pending.find ('\n'))
        {
            const auto line = juce::String::fromUTF8 (pending.data(), (int) end).trim();
            pending.erase (0, end + 1);
            if (line.isEmpty()) continue;
            const auto reply = answer (line);
            const auto bytes = reply.toStdString() + "\n";
            if (client.write (bytes.data(), (int) bytes.size()) != (int) bytes.size()) return;
            if (reply.contains ("\"wrong key\"")) return; // and no more tries on this connection
        }
    }
}

static juce::String failure (const juce::String& why)
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("ok", false);
    o->setProperty ("error", why);
    return juce::JSON::toString (juce::var (o.get()), true);
}

juce::String ControlServer::answer (const juce::String& line)
{
    juce::var request;
    if (juce::JSON::parse (line, request).failed() || ! request.isObject()) return failure ("Send one JSON object a line");
    if (! sameKey (request.getProperty ("key", {}).toString(), key))
    {
        juce::Thread::sleep (300); // so that guessing is slow
        return failure ("wrong key");
    }

    struct Waiting { juce::WaitableEvent done; juce::var result; };
    auto waiting = std::make_shared<Waiting>();
    juce::MessageManager::callAsync ([waiting, request, handler = handler, alive = alive]
    {
        if (alive->yes)
        {
            try { waiting->result = handler (request); }
            catch (const std::exception& e) { waiting->result = juce::JSON::parse (failure (e.what())); }
        }
        waiting->done.signal();
    });
    while (! waiting->done.wait (100))
        if (threadShouldExit()) return failure ("EasyKeys is stopping");

    auto result = waiting->result;
    if (! result.isObject()) return failure ("EasyKeys is stopping");
    if (! result.hasProperty ("ok")) result.getDynamicObject()->setProperty ("ok", true);
    return juce::JSON::toString (result, true);
}

} // namespace ek
