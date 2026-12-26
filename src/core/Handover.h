#pragma once

#include <atomic>
#include <memory>
#include <vector>

namespace ek
{

/** Gives something big, made on the message thread, to the audio thread, which neither waits nor frees anything.

    The audio thread announces what it is about to use, and only takes it if it is still wanted after that; the
    message thread changes what is wanted first and then looks at what was announced. So whatever is neither wanted,
    announced nor in use can go. Each side is one thread at a time. */
template <typename T>
class Handover
{
public:
    /** Message thread. What was given before goes once the audio thread has let go of it, at the next give() or tidy(). */
    void give (std::shared_ptr<T> next)
    {
        auto* raw = next.get();
        if (next != nullptr) kept.push_back (std::move (next));
        wanted.store (raw);
        tidy();
    }

    void tidy()
    {
        const auto *a = wanted.load(), *b = announced.load(), *c = heard.load();
        std::erase_if (kept, [&] (const auto& k) { return k.get() != a && k.get() != b && k.get() != c; });
    }

    /** What was given last, for the message thread. */
    std::shared_ptr<T> latest() const
    {
        const auto* w = wanted.load();
        for (const auto& k : kept) if (k.get() == w) return k;
        return {};
    }

    // Audio thread
    bool hasNew() const noexcept { return wanted.load() != inUse; }
    T* current() const noexcept  { return inUse; }
    /** Takes what is wanted, or stays with what there is if that has just changed again. */
    T* take() noexcept
    {
        auto* w = wanted.load();
        if (w == inUse) return inUse;
        announced.store (w);
        if (wanted.load() == w) { inUse = w; heard.store (w); }
        return inUse;
    }

private:
    std::vector<std::shared_ptr<T>> kept;
    std::atomic<T*> wanted { nullptr }, announced { nullptr }, heard { nullptr };
    T* inUse = nullptr;
};

} // namespace ek
