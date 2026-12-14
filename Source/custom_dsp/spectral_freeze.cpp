/**
    bespoke synth, a software modular synthesizer
    Copyright (C) 2021 Ryan Challinor (contact: awwbees@gmail.com)

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
**/
//
//  spectral_freeze.cpp
//  dynamicmodule preset: phase-vocoder spectral freeze
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace
{
   constexpr float kPi = 3.14159265358979323846f;
   constexpr float kTwoPi = kPi * 2.0f;
   constexpr int kFftSize = 1024;
   constexpr int kHopSize = 256;
   constexpr int kBinCount = kFftSize / 2 + 1;
   constexpr int kMaxChannels = 8;
   constexpr float kOverlapScale = 2.0f / 3.0f;

   void Fft(std::vector<std::complex<float>>& data, bool inverse)
   {
      const int n = static_cast<int>(data.size());
      for (int i = 1, j = 0; i < n; ++i)
      {
         int bit = n >> 1;
         for (; j & bit; bit >>= 1)
            j ^= bit;
         j ^= bit;
         if (i < j)
            std::swap(data[i], data[j]);
      }

      for (int length = 2; length <= n; length <<= 1)
      {
         const float angle = (inverse ? kTwoPi : -kTwoPi) / static_cast<float>(length);
         const std::complex<float> step(std::cos(angle), std::sin(angle));
         for (int offset = 0; offset < n; offset += length)
         {
            std::complex<float> w(1.0f, 0.0f);
            for (int i = 0; i < length / 2; ++i)
            {
               const std::complex<float> even = data[offset + i];
               const std::complex<float> odd = data[offset + i + length / 2] * w;
               data[offset + i] = even + odd;
               data[offset + i + length / 2] = even - odd;
               w *= step;
            }
         }
      }

      if (inverse)
      {
         const float scale = 1.0f / static_cast<float>(n);
         for (auto& value : data)
            value *= scale;
      }
   }

   float WrapPhase(float phase)
   {
      while (phase > kPi)
         phase -= kTwoPi;
      while (phase < -kPi)
         phase += kTwoPi;
      return phase;
   }

   struct ChannelState
   {
      std::vector<float> inputFifo;
      std::vector<float> outputFifo;
      std::vector<float> frozenMagnitude;
      std::vector<float> frozenPhase;
      std::vector<float> synthesisPhase;
      std::vector<float> smoothMagnitude;
      std::vector<float> feedbackMagnitude;
      bool hasFrozenSpectrum{ false };
   };
}

class SpectralFreeze : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mWindow.resize(kFftSize);
      for (int i = 0; i < kFftSize; ++i)
         mWindow[i] = 0.5f - 0.5f * std::cos(kTwoPi * static_cast<float>(i) / static_cast<float>(kFftSize - 1));

      mFft.resize(kFftSize);
      mFrameMagnitude.assign(kBinCount, 0.0f);
      mFramePhase.assign(kBinCount, 0.0f);
      mOutputMagnitude.assign(kBinCount, 0.0f);
      mOutputPhase.assign(kBinCount, 0.0f);

      mChannels.assign(kMaxChannels, ChannelState());
      for (auto& channel : mChannels)
      {
         channel.inputFifo.assign(kFftSize, 0.0f);
         channel.outputFifo.assign(kFftSize, 0.0f);
         channel.frozenMagnitude.assign(kBinCount, 0.0f);
         channel.frozenPhase.assign(kBinCount, 0.0f);
         channel.synthesisPhase.assign(kBinCount, 0.0f);
         channel.smoothMagnitude.assign(kBinCount, 0.0f);
         channel.feedbackMagnitude.assign(kBinCount, 0.0f);
      }

      mInputWrite = 0;
      mOutputRead = 0;
      mHopCounter = 0;
      mFrozenLastFrame = false;
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      const int channels = std::min(numChannels, kMaxChannels);
      const bool freeze = params[0] > 0.5f;
      const int binShift = static_cast<int>(std::lround((params[1] - 0.5f) * 160.0f));
      const float smoothCoefficient = 1.0f - params[2] * 0.97f;
      const float feedback = params[3] * 0.8f;
      const float tiltExponent = (params[4] - 0.5f) * 2.0f;
      const float width = 0.25f + params[5] * 1.75f;
      const float liveBlend = params[6];
      const float wetMix = params[7];

      if (freeze && !mFrozenLastFrame)
      {
         for (int ch = 0; ch < channels; ++ch)
            mChannels[ch].hasFrozenSpectrum = false;
      }
      if (!freeze)
      {
         for (int ch = 0; ch < channels; ++ch)
            mChannels[ch].hasFrozenSpectrum = false;
      }
      mFrozenLastFrame = freeze;

      for (int i = 0; i < numSamples; ++i)
      {
         float wetSample[kMaxChannels]{ };
         float drySample[kMaxChannels]{ };
         for (int ch = 0; ch < channels; ++ch)
         {
            drySample[ch] = inputs[ch][i];
            wetSample[ch] = mChannels[ch].outputFifo[mOutputRead];
            mChannels[ch].outputFifo[mOutputRead] = 0.0f;
            mChannels[ch].inputFifo[mInputWrite] = drySample[ch];
         }

         if (channels >= 2)
         {
            const float mid = (wetSample[0] + wetSample[1]) * 0.5f;
            const float side = (wetSample[0] - wetSample[1]) * 0.5f * width;
            wetSample[0] = mid + side;
            wetSample[1] = mid - side;
         }

         for (int ch = 0; ch < channels; ++ch)
            outputs[ch][i] = drySample[ch] * (1.0f - wetMix) + wetSample[ch] * wetMix;
         for (int ch = channels; ch < numChannels; ++ch)
            outputs[ch][i] = inputs[ch][i];

         mInputWrite = (mInputWrite + 1) % kFftSize;
         mOutputRead = (mOutputRead + 1) % kFftSize;
         ++mHopCounter;
         if (mHopCounter >= kHopSize)
         {
            mHopCounter = 0;
            ProcessFrame(channels, freeze, binShift, smoothCoefficient, feedback, tiltExponent, liveBlend);
         }
      }
   }

private:
   void ProcessFrame(int channels, bool freeze, int binShift, float smoothCoefficient, float feedback, float tiltExponent, float liveBlend)
   {
      const float expectedAdvance = kTwoPi * static_cast<float>(kHopSize) / static_cast<float>(kFftSize);

      for (int ch = 0; ch < channels; ++ch)
      {
         ChannelState& state = mChannels[ch];
         for (int i = 0; i < kFftSize; ++i)
         {
            const float sample = state.inputFifo[(mInputWrite + i) % kFftSize] * mWindow[i];
            mFft[i] = std::complex<float>(sample, 0.0f);
         }
         Fft(mFft, false);

         for (int k = 0; k < kBinCount; ++k)
         {
            mFrameMagnitude[k] = std::abs(mFft[k]);
            mFramePhase[k] = std::arg(mFft[k]);
         }

         if (freeze)
         {
            if (!state.hasFrozenSpectrum)
            {
               state.frozenMagnitude = mFrameMagnitude;
               state.frozenPhase = mFramePhase;
               state.synthesisPhase = mFramePhase;
               state.hasFrozenSpectrum = true;
            }
            else
            {
               for (int k = 0; k < kBinCount; ++k)
                  state.synthesisPhase[k] = WrapPhase(state.synthesisPhase[k] + expectedAdvance * static_cast<float>(k));
            }
         }

         for (int k = 0; k < kBinCount; ++k)
         {
            const int source = std::clamp(k - binShift, 0, kBinCount - 1);
            float magnitude;
            float phase;
            if (freeze)
            {
               magnitude = state.frozenMagnitude[source];
               phase = state.synthesisPhase[std::clamp(k, 0, kBinCount - 1)];
               if (liveBlend > 0.0f)
                  magnitude += (mFrameMagnitude[source] - magnitude) * liveBlend * 0.85f;
            }
            else
            {
               magnitude = mFrameMagnitude[source];
               phase = mFramePhase[source];
               state.frozenMagnitude[k] = mFrameMagnitude[k];
               state.frozenPhase[k] = mFramePhase[k];
               state.synthesisPhase[k] = mFramePhase[k];
            }

            const float normalizedFrequency = static_cast<float>(k) / static_cast<float>(kBinCount - 1);
            const float tiltGain = std::pow(std::max(0.001f, 1.0f - normalizedFrequency), tiltExponent);
            magnitude *= tiltGain;

            state.smoothMagnitude[k] += (magnitude - state.smoothMagnitude[k]) * smoothCoefficient;
            magnitude = state.smoothMagnitude[k];

            if (feedback > 0.0f)
            {
               magnitude = magnitude * (1.0f - feedback * 0.35f) + state.feedbackMagnitude[k] * feedback * 0.35f;
               state.feedbackMagnitude[k] = magnitude;
            }

            mOutputMagnitude[k] = magnitude;
            mOutputPhase[k] = phase;
         }

         for (int k = 0; k < kFftSize; ++k)
         {
            if (k < kBinCount)
               mFft[k] = std::polar(mOutputMagnitude[k], mOutputPhase[k]);
            else
               mFft[k] = std::conj(mFft[kFftSize - k]);
         }
         mFft[0] = std::complex<float>(mOutputMagnitude[0], 0.0f);
         mFft[kFftSize / 2] = std::complex<float>(mOutputMagnitude[kFftSize / 2], 0.0f);
         Fft(mFft, true);

         for (int i = 0; i < kFftSize; ++i)
            state.outputFifo[(mOutputRead + i) % kFftSize] += mFft[i].real() * mWindow[i] * kOverlapScale;
      }
   }

   double mSampleRate{ 44100.0 };
   std::vector<float> mWindow;
   std::vector<std::complex<float>> mFft;
   std::vector<float> mFrameMagnitude;
   std::vector<float> mFramePhase;
   std::vector<float> mOutputMagnitude;
   std::vector<float> mOutputPhase;
   std::vector<ChannelState> mChannels;
   int mInputWrite{ 0 };
   int mOutputRead{ 0 };
   int mHopCounter{ 0 };
   bool mFrozenLastFrame{ false };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new SpectralFreeze();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Спектральная заморозка",
      "STFT-заморозка спектра с питчем, смазкой и обратной связью",
      { "заморозка", "питч", "смазка", "федбек", "наклон", "стерео", "вход", "микс" }
   };
   return &metadata;
}
