Program name: EasyKeys

Goal: Similar goal to Apple MainStage, a keyboard focused performance engine.

Features:
- Cross platform: Win/Linux/Mac
- GPL plugins should be built in for an easy to use experience
- ASIO or low latency engineering

- I would like it to have an assortment of GPL (or free to use/modify) instruments and effects:
  - Looking strongly at the following:
    - CA-72 by Idle Foundry
    - Cardinal
    - Kong M100
    - Dexed
    - arp-2600-studio by eric-rolph - MIT license - not a VST but might be a good starting point
    - Obxd by 2DaT - GPL3
    - AT101V
    - Pro-55 by TruexAudio - AGPL3 license
    - JE8086 - Roland Jupiter clone - GPL3 - requires legally owned rom files
    - Surge XT
    - jc303
    - Aeolus
    - Just-a-Sample by BOBONA - MIT license
  - classic synths clones: minimoog, DX7, Arp2600, etc
  - one or more "workstation" instruments that can play sample banks
    - piano sounds
    - string sounds
    - clavinet
    - bells
  - modern synth clones: e.g. Massive, Serum, FM with good modulation, etc
  - a modular environment such as Cardinal
  - a wide assortment of effects, whatever is available GPL but hopefully not too much of the same type
  - a vocoder that can take microphone input
  

- A song which can have one or more "layouts"
  - songs can have a backing track
  - audio inputs (i.e. mic/guitar) should be able to be routed to effects chains
  - audio inputs should have a good way of working with the vocoder
  - song should have a mixer
- A layout, which can have one or more "keysplits"
- A keysplit which is one or more "chains" arranged across a keyboard
  - keysplits should support layering more than one sound per key
  - keysplit should have a mixer
- A chain which is an instrument followed by zero or more effect modules made up of "presets"
- A preset is the typical VST preset, which should be backed up into the chain so it can't be lost

