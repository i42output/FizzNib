// FizzNib - its sounds
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sounds.hpp"

#include <neogfx/audio/audio_clip.hpp>
#include <neogfx/audio/audio_sample.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace fizznib
{
    namespace ng = neogfx;

    bool sounds::play(fs::path const& aSound, double aLeastSeconds)
    {
        constexpr ng::audio_sample_rate rate = 48000;
        std::vector<float> samples;
        auto channels = ng::audio_channel::None;
        try
        {
            // (a file is read here, as its name can have anything in it)
            auto const name = path_to_utf8(aSound);
            auto const contents = name.starts_with(":/") ? std::optional<std::string>{ "" } : read_file(aSound);
            if (!contents) return false;
            auto const clip = contents->empty() ? ng::make_ref<ng::audio_clip>(ng::string{ name }, rate) : ng::make_ref<ng::audio_clip>(contents->data(), contents->size(), rate);
            auto const size = static_cast<std::size_t>(clip->length() * ng::channel_count(clip->channels()));
            if (size == 0) return false;
            channels = clip->channels();
            auto const times = std::max(1.0, std::ceil(aLeastSeconds * static_cast<double>(rate) / static_cast<double>(clip->length())));
            for (double i = 0.0; i < times; ++i) samples.insert(samples.end(), clip->cdata(), clip->cdata() + size);
        }
        catch (std::exception const&) { return false; }
        try
        {
            auto const length = std::chrono::milliseconds{ samples.size() / ng::channel_count(channels) * 1000 / rate };
            if (iDevice == nullptr) iDevice = &ng::service<ng::i_audio>().create_playback_device(ng::audio_data_format{ ng::audio_sample_format::F32, 2u, rate });
            iSample = ng::make_ref<ng::audio_sample>(rate, std::move(samples), channels);
            iDevice->start();
            iDevice->play(*iSample);
            iUntil = std::chrono::steady_clock::now() + length + std::chrono::milliseconds{ 500 };
        }
        catch (std::exception const&) {} // (e.g. there's nothing to play it with)
        return true;
    }

    void sounds::rest()
    {
        if (iDevice == nullptr || std::chrono::steady_clock::now() < iUntil) return;
        iDevice->stop();
        ng::service<ng::i_audio>().destroy_device(*std::exchange(iDevice, nullptr));
    }
}
