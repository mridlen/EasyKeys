#pragma once

#include "Graphs.h"

namespace ek
{

/** Front panel of any built-in module, drawn from the module's own description. */
class ModulePanel final : public juce::Component, private juce::Timer
{
public:
    explicit ModulePanel (Module&);
    ~ModulePanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    std::function<void (Module::Remedy)> onRemedy; // the button next to the status was pressed

    void showPage (int);
    int currentPage() const noexcept { return page; }
    const Module& shows() const noexcept { return module; }

private:
    class SectionView;
    void timerCallback() override;
    juce::Rectangle<int> tabArea (int i) const;

    Module& module;
    std::vector<Page> pages;
    std::vector<std::vector<std::unique_ptr<SectionView>>> rows;
    int page = 0;
    juce::String status, madeBy;
    juce::TextButton fix;
    Module::Remedy remedy = Module::Remedy::none;
    void showRemedy();
    static constexpr int headerHeight = 38, gap = 8;
};

} // namespace ek
