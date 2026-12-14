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
//  hex_glitch.cpp
//  dynamicmodule preset: buffer-repeat hexadecimal glitch processor
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace
{
   constexpr int kMaxChannels = 8;
}

class HexGlitch : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mBufferLength = std::max(8192, static_cast<int>(mSampleRate * 2.0));
      mBuffers.assign(kMaxChannels, std::vector<float>(mBufferLength, 0.0f));
      mHoldSamples.assign(kMaxChannels, 0.0f);
      mHoldCounters.assign(kMaxChannels, 0);
      mWritePosition = 0;
      mBlockCounter = 0;
      mGlitchRemaining = 0;
      mGlitchReadPosition = 0;
      mGlitchDirection = 1;
      mRandomState = 0xC0FFEEu;
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      const int channels = std::min(numChannels, kMaxChannels);
      const float probability = params[0] * 0.35f;
      const int blockSize = 8 + static_cast<int>(params[1] * params[1] * 2040.0f);
      const int repeatBlocks = 1 + static_cast<int>(params[2] * 7.0f);
      const bool reverse = params[3] > 0.5f;
      const int bits = 2 + static_cast<int>(params[4] * 10.0f);
      const float levels = static_cast<float>((1u << std::min(bits, 15)) - 1u);
      const int holdLength = 1 + static_cast<int>(params[5] * params[5] * 63.0f);
      const int stereoOffset = static_cast<int>(params[6] * 256.0f);
      const float wetMix = params[7];

      for (int i = 0; i < numSamples; ++i)
      {
         if (mBlockCounter <= 0)
         {
            mBlockCounter = blockSize;
            if (mGlitchRemaining <= 0 && NextRandom() < probability)
            {
               const int back = blockSize * repeatBlocks;
               mGlitchReadPosition = Wrap(mWritePosition - back);
               mGlitchDirection = reverse ? -1 : 1;
               mGlitchRemaining = blockSize;
            }
         }

         for (int ch = 0; ch < channels; ++ch)
         {
            const float dry = inputs[ch][i];
            mBuffers[ch][mWritePosition] = dry;

            float wet = dry;
            if (mGlitchRemaining > 0)
            {
               const int offset = ch == 1 ? stereoOffset : 0;
               wet = mBuffers[ch][Wrap(mGlitchReadPosition + offset)];
            }

            if (mHoldCounters[ch] <= 0)
            {
               wet = std::floor(wet * levels + 0.5f) / levels;
               mHoldSamples[ch] = wet;
               mHoldCounters[ch] = holdLength;
            }
            else
            {
               wet = mHoldSamples[ch];
            }

            outputs[ch][i] = dry + (wet - dry) * wetMix;
            --mHoldCounters[ch];
         }

         for (int ch = channels; ch < numChannels; ++ch)
            outputs[ch][i] = inputs[ch][i];

         mGlitchReadPosition = Wrap(mGlitchReadPosition + mGlitchDirection);
         if (mGlitchRemaining > 0)
            --mGlitchRemaining;
         --mBlockCounter;
         mWritePosition = Wrap(mWritePosition + 1);
      }
   }

private:
   int Wrap(int position) const
   {
      position %= mBufferLength;
      if (position < 0)
         position += mBufferLength;
      return position;
   }

   float NextRandom()
   {
      mRandomState ^= mRandomState << 13;
      mRandomState ^= mRandomState >> 17;
      mRandomState ^= mRandomState << 5;
      return static_cast<float>(mRandomState & 0xFFFFFFu) / 16777215.0f;
   }

   double mSampleRate{ 44100.0 };
   int mBufferLength{ 0 };
   std::vector<std::vector<float>> mBuffers;
   std::vector<float> mHoldSamples;
   std::vector<int> mHoldCounters;
   int mWritePosition{ 0 };
   int mBlockCounter{ 0 };
   int mGlitchRemaining{ 0 };
   int mGlitchReadPosition{ 0 };
   int mGlitchDirection{ 1 };
   uint32_t mRandomState{ 0xC0FFEEu };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new HexGlitch();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Hex-глитч",
      "Повтор и реверс буфера, биткраш и прореживание",
      { "вероятность", "размер блока", "повтор", "реверс", "битность", "прореживание", "стерео", "микс" }
   };
   return &metadata;
}
