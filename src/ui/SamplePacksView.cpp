#include "SamplePacksView.h"
#include "../instruments/Samples.h"

namespace ek
{

class SamplePacksView::Row final : public juce::Component
{
public:
    static constexpr int height = 74;

    Row (SamplePacksView& v, const SamplePack& p) : view (v), pack (p)
    {
        button.setWantsKeyboardFocus (false);
        button.onClick = [this] { press(); };
        addAndMakeVisible (button);
        refresh();
    }

    const SamplePack& pack;
    bool isMissing() const { return ! installed && (status.state == SampleDownloads::State::idle || status.state == SampleDownloads::State::failed); }

    void refresh()
    {
        auto now = view.downloads.statusOf (pack);
        const auto isThere = pack.isInstalled();
        if (button.getButtonText().isNotEmpty() && isThere == installed && now.state == status.state && now.done == status.done && now.problem == status.problem) return;
        status = std::move (now);
        installed = isThere;
        using S = SampleDownloads::State;
        const auto busy = status.state != S::idle && status.state != S::failed;
        button.setButtonText (busy ? "Cancel" : installed ? "Remove" : status.state == S::failed ? "Try again" : "Download");
        button.setTitle (button.getButtonText() + " " + pack.name);
        button.setVisible (! installed || busy || pack.canBeRemoved());
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using S = SampleDownloads::State;
        auto r = getLocalBounds().withTrimmedBottom (8);
        g.setColour (theme::background);
        g.fillRoundedRectangle (r.toFloat(), theme::corner);
        r = r.reduced (14, 8).withTrimmedRight (124);
        auto top = r.removeFromTop (26);
        g.setColour (theme::text);
        g.setFont (theme::body (17.0f, true));
        g.drawText (pack.name, top, juce::Justification::centredLeft);
        g.setColour (theme::dim);
        g.setFont (theme::label (14.5f));
        g.drawText (pack.size(), top, juce::Justification::centredRight);

        if (status.state == S::downloading || status.state == S::checking || status.state == S::waiting)
        {
            const auto percent = juce::String (juce::roundToInt (status.done * 100.0f)) + "%";
            g.drawText (status.state == S::waiting ? "Waiting" : status.state == S::checking ? "Unpacking" : percent, r.removeFromRight (70), juce::Justification::centredRight);
            const auto bar = r.toFloat().withSizeKeepingCentre ((float) r.getWidth(), 8.0f);
            g.setColour (theme::raised);
            g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (theme::amber);
            if (status.done > 0.0f) g.fillRoundedRectangle (bar.withWidth (juce::jmax (8.0f, bar.getWidth() * status.done)), 4.0f);
            return;
        }
        g.setColour (status.state == S::failed ? theme::danger : theme::dim);
        g.setFont (theme::body (14.5f));
        g.drawText (status.state == S::failed ? status.problem : pack.description, r, juce::Justification::centredLeft);
    }

    void resized() override { button.setBounds (getLocalBounds().withTrimmedBottom (8).removeFromRight (124).withSizeKeepingCentre (100, 32)); }

private:
    void press()
    {
        using S = SampleDownloads::State;
        if (status.state != S::idle && status.state != S::failed) view.downloads.cancel (pack);
        else if (! installed)                                     view.downloads.start (pack);
        else
        {
            juce::Component::SafePointer<Row> self (this);
            const auto o = juce::MessageBoxOptions().withTitle ("Remove " + pack.name + "?").withMessage ("Sounds that use it stay silent until you download it again.")
                                                    .withButton ("Remove", 1).withButton ("Keep", 0).withAssociatedComponent (this);
            juce::AlertWindow::showAsync (o, [self] (int answer)
            {
                if (self == nullptr || answer != 1) return;
                const auto result = self->pack.remove();
                if (result.failed())
                    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Not removed").withMessage (result.getErrorMessage() + ".").withButton ("OK", 0).withAssociatedComponent (self), std::function<void (int)>());
                self->refresh();
                if (self->view.onRemoved) self->view.onRemoved();
            });
        }
        refresh();
    }

    SamplePacksView& view;
    SampleDownloads::Status status;
    bool installed = false;
    juce::TextButton button;
};

SamplePacksView::SamplePacksView (SampleDownloads& d, std::function<void()> f) : downloads (d), onRemoved (std::move (f))
{
    for (const auto& p : SamplePack::all())
    {
        rows.push_back (std::make_unique<Row> (*this, p));
        addAndMakeVisible (*rows.back());
    }
    all.setWantsKeyboardFocus (false);
    all.onClick = [this] { for (auto& r : rows) if (r->isMissing()) downloads.start (r->pack); timerCallback(); };
    addChildComponent (all);
    setSize (600, 92 + (int) rows.size() * Row::height);
    timerCallback();
    startTimerHz (10);
}

SamplePacksView::~SamplePacksView() = default;

void SamplePacksView::timerCallback()
{
    juce::int64 bytes = 0;
    int missing = 0;
    for (auto& r : rows)
    {
        r->refresh();
        if (r->isMissing()) { ++missing; bytes += r->pack.bytes; }
    }
    all.setVisible (missing > 1);
    all.setButtonText ("Download all (" + juce::String (juce::roundToInt ((double) bytes / 1.0e6)) + " MB)");
}

void SamplePacksView::paint (juce::Graphics& g)
{
    g.fillAll (theme::panel);
    auto r = getLocalBounds().reduced (14, 12);
    g.setColour (theme::text);
    g.setFont (theme::body (15.5f));
    g.drawText ("Recordings of real instruments. You can go on playing meanwhile.", r.removeFromTop (34), juce::Justification::centredLeft);
    g.setColour (theme::dim);
    g.setFont (theme::label (13.5f));
    g.drawText ("Kept in " + SampleStore::downloadFolder().getFullPathName(), r.removeFromBottom (22), juce::Justification::centredLeft);
}

void SamplePacksView::resized()
{
    auto r = getLocalBounds().reduced (14, 12);
    auto top = r.removeFromTop (34);
    all.setBounds (top.removeFromRight (170).withHeight (32));
    r.removeFromTop (10);
    for (auto& row : rows) row->setBounds (r.removeFromTop (Row::height));
}

} // namespace ek
