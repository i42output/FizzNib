// FizzNib - its sounds: see res/timer.wav and res/target.wav
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

#include <neogfx/neogfx.hpp>
#include <neogfx/audio/i_audio.hpp>
#include <neogfx/audio/i_audio_sample.hpp>

#include <chrono>
#include <string>

namespace fizznib
{
    class sounds
    {
    public:
        // a file or a resource, again and again if it isn't as long as it must be; false: that isn't a sound (nothing's played if nothing can be)
        bool play(fs::path const& aSound, double aLeastSeconds = 0.0);
        void rest(); // to be called now and then: nothing's kept running once there's nothing to hear
    private:
        neogfx::i_audio_device* iDevice = nullptr; // (neoGFX's) while there's something to hear: started again after being stopped, one can be silent
        neogfx::ref_ptr<neogfx::i_audio_sample> iSample;
        std::chrono::steady_clock::time_point iUntil{};
    };
}
