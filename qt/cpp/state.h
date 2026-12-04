#pragma once

struct AudioState
{
    int volume;
    bool sinkMuted;
    int sourceVolume;
    bool sourceMuted;
    int maximum;
    int step;
};

struct ToggleState
{
    bool on;
    bool enabled;
};
