#include "PerformanceView.h"

namespace ek
{

namespace
{
juce::Component::SafePointer<juce::DialogWindow> openWindow;

constexpr int width = 600, margin = 16, line = 22, coreRow = 20;

juce::String percent (double share) { return share < 0.0 ? juce::String ("-") : juce::String (juce::roundToInt (share * 100.0)) + "%"; }
} // namespace

PerformanceView::PerformanceView (AudioHost& h) : host (h)
{
    setOpaque (true);
    dropoutsAtStart = host.dropouts();
    system.sample(); // the first gives what the next one is measured from
    startTimer (250);
}

PerformanceView::~PerformanceView() { stopTimer(); }

int PerformanceView::heightFor (int cores)
{
    // Sound: a heading and three rows; the cores: a heading and a row each; the processes: a heading, the column
    // names, five rows, how many were started, and what this costs
    return margin + line * 4 + 10 + line + juce::jmax (1, cores) * coreRow + 10 + line * 10 + margin;
}

void PerformanceView::toggle (AudioHost& host, juce::Component* around)
{
    if (openWindow != nullptr) { openWindow->closeButtonPressed(); return; }
    auto* v = new PerformanceView (host);
    v->setSize (width, heightFor (juce::SystemStats::getNumCpus()));
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (v);
    o.dialogTitle = "What the computer is doing";
    o.dialogBackgroundColour = theme::panel;
    o.componentToCentreAround = around;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.escapeKeyTriggersCloseButton = true;
    openWindow = o.launchAsync();
}

void PerformanceView::timerCallback()
{
    const auto began = juce::Time::getMillisecondCounterHiRes();
    system.sample();
    const auto& cores = system.cores();
    if (history.size() != cores.size()) history.assign (cores.size(), {});
    for (size_t i = 0; i < cores.size(); ++i)
    {
        history[i].push_back (cores[i]);
        if ((int) history[i].size() > historyLength) history[i].erase (history[i].begin());
    }
    load = (float) host.devices.getCpuUsage();
    loadPeak = juce::jmax (loadPeak, load);
    dropoutsNow = host.dropouts();
    const auto sampled = juce::Time::getMillisecondCounterHiRes() - began;
    costMs = costMs * 0.8 + (sampled + paintMs) * 0.2;
    if (getHeight() != heightFor ((int) cores.size()) && ! cores.empty()) setSize (width, heightFor ((int) cores.size()));
    repaint();
}

void PerformanceView::paint (juce::Graphics& g)
{
    const auto began = juce::Time::getMillisecondCounterHiRes();
    g.fillAll (theme::panel);
    auto r = getLocalBounds().reduced (margin, margin);

    const auto heading = [&] (const juce::String& text)
    {
        g.setColour (theme::text);
        g.setFont (theme::body (16.0f, true));
        g.drawText (text, r.removeFromTop (line), juce::Justification::centredLeft);
    };
    const auto row = [&] (const juce::String& name, const juce::String& value)
    {
        auto b = r.removeFromTop (line);
        g.setFont (theme::label (14.5f));
        g.setColour (theme::dim);
        g.drawText (name, b.removeFromLeft (220), juce::Justification::centredLeft);
        g.setColour (theme::text);
        g.drawText (value, b, juce::Justification::centredLeft);
    };
    const auto bar = [&] (juce::Rectangle<int> b, float share, juce::Colour c)
    {
        g.setColour (theme::raised);
        g.fillRoundedRectangle (b.toFloat(), 3.0f);
        g.setColour (c);
        g.fillRoundedRectangle (b.toFloat().withWidth ((float) b.getWidth() * juce::jlimit (0.0f, 1.0f, share)), 3.0f);
    };

    // The audio
    heading ("Sound");
    {
        auto b = r.removeFromTop (line);
        g.setFont (theme::label (14.5f));
        g.setColour (theme::dim);
        g.drawText ("Time each block takes", b.removeFromLeft (220), juce::Justification::centredLeft);
        g.setColour (theme::text);
        g.drawText (percent (load) + "  (highest " + percent (loadPeak) + ")", b.removeFromRight (150), juce::Justification::centredRight);
        bar (b.reduced (0, 5), load, load > 0.8f ? theme::danger : theme::amber);
    }
    row ("Latency", juce::String (host.latencyMs(), 1) + " ms, " + juce::String (host.helperThreads()) + " helper threads");
    row ("Dropouts while open", dropoutsAtStart < 0 || dropoutsNow < 0 ? juce::String ("not told by this sound card")
                                                                       : juce::String (dropoutsNow - dropoutsAtStart));
    r.removeFromTop (10);

    // Each core
    const auto& cores = system.cores();
    heading ("Each core of the computer");
    if (cores.empty())
    {
        g.setFont (theme::label (14.5f));
        g.setColour (theme::dim);
        g.drawText ("Measuring...", r.removeFromTop (coreRow), juce::Justification::centredLeft);
    }
    for (size_t i = 0; i < cores.size(); ++i)
    {
        auto b = r.removeFromTop (coreRow).reduced (0, 3);
        g.setFont (theme::label (13.0f));
        g.setColour (theme::dim);
        g.drawText (juce::String ((int) i + 1), b.removeFromLeft (28), juce::Justification::centredLeft);
        g.drawText (percent (cores[i]), b.removeFromRight (48), juce::Justification::centredRight);
        // Now, then the last fifteen seconds beside it
        auto now = b.removeFromLeft (180);
        bar (now, cores[i], cores[i] > 0.9f ? theme::danger : theme::amber);
        b.removeFromLeft (12);
        if (i < history.size() && history[i].size() > 1)
        {
            juce::Path p;
            const auto& h = history[i];
            for (size_t k = 0; k < h.size(); ++k)
            {
                const auto x = (float) b.getX() + (float) b.getWidth() * (float) (k + (size_t) historyLength - h.size()) / (float) (historyLength - 1);
                const auto y = (float) b.getBottom() - (float) b.getHeight() * h[k];
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (theme::amber.withAlpha (0.8f));
            g.strokePath (p, juce::PathStrokeType (1.5f));
        }
    }
    r.removeFromTop (10);

    // The processes
    heading ("EasyKeys and the processes it started");
    {
        auto b = r.removeFromTop (line);
        g.setFont (theme::label (13.0f));
        g.setColour (theme::dim);
        g.drawText ("Name", b.removeFromLeft (220), juce::Justification::centredLeft);
        g.drawText ("Of one core", b.removeFromLeft (100), juce::Justification::centredRight);
        g.drawText ("Memory", b.removeFromLeft (100), juce::Justification::centredRight);
        g.drawText ("Threads", b.removeFromLeft (100), juce::Justification::centredRight);
    }
    const auto& procs = system.processes();
    constexpr int shownRows = 5;
    for (int i = 0; i < shownRows; ++i)
    {
        auto b = r.removeFromTop (line);
        if (i >= (int) procs.size()) continue;
        g.setFont (theme::label (14.5f));
        g.setColour (theme::text);
        if (i == shownRows - 1 && (int) procs.size() > shownRows)
        {
            g.drawText ("and " + juce::String ((int) procs.size() - (shownRows - 1)) + " more", b, juce::Justification::centredLeft);
            continue;
        }
        const auto& p = procs[(size_t) i];
        g.drawText ((i == 0 ? juce::String ("EasyKeys") : p.name) + "  (" + juce::String (p.pid) + ")", b.removeFromLeft (220), juce::Justification::centredLeft);
        g.drawText (percent (p.cpu), b.removeFromLeft (100), juce::Justification::centredRight);
        g.drawText (p.memoryMB < 0.0 ? juce::String ("-") : juce::String (juce::roundToInt (p.memoryMB)) + " MB", b.removeFromLeft (100), juce::Justification::centredRight);
        g.drawText (p.threads < 0 ? juce::String ("-") : juce::String (p.threads), b.removeFromLeft (100), juce::Justification::centredRight);
    }
    row ("Started since EasyKeys began", juce::String (SystemUse::processesStarted()) + " (plugins and plugin scans)");

    // What this costs
    g.setFont (theme::label (13.0f));
    g.setColour (theme::dim);
    g.drawText ("Measuring and drawing this: " + juce::String (costMs, 2) + " ms four times a second ("
                    + juce::String (costMs * 4.0 / 10.0, 2) + "% of one core). Nothing is measured while it is closed.",
                r.removeFromTop (line), juce::Justification::centredLeft);
    paintMs = juce::Time::getMillisecondCounterHiRes() - began;
}

} // namespace ek
