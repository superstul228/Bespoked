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
//  chaos_lfo.cpp
//  dynamicmodule preset: chaotic modulation effect and tone generator
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>

namespace
{
   constexpr float kPi = 3.14159265358979323846f;
}

class ChaosLfo : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mX = 0.37f;
      mY = 0.61f;
      mZ = 0.83f;
      mSmooth = 0.5f;
      mTonePhase = 0.0f;
      mControlCounter = 0;
      mFilterLeft = 0.0f;
      mFilterRight = 0.0f;
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      const float rate = 0.05f * std::pow(2.0f, params[0] * 8.0f);
      const float chaos = 3.5f + params[1] * 0.49f;
      const float shape = params[2];
      const float depth = params[3];
      const float filterBase = 80.0f * std::pow(2.0f, params[4] * 7.2f);
      const float panAmount = params[5];
      const float toneFrequency = 24.0f * std::pow(2.0f, params[6] * 4.5f);
      const float wetMix = params[7];
      const int controlSamples = std::max(1, static_cast<int>(mSampleRate / rate));
      const float toneIncrement = toneFrequency / static_cast<float>(mSampleRate);

      for (int i = 0; i < numSamples; ++i)
      {
         if (mControlCounter <= 0)
         {
            mX = chaos * mX * (1.0f - mX);
            mY = std::min(0.98f, chaos + 0.01f) * mY * (1.0f - mY);
            mZ = std::min(0.99f, chaos + 0.02f) * mZ * (1.0f - mZ);
            mX = std::clamp(mX, 0.01f, 0.99f);
            mY = std::clamp(mY, 0.01f, 0.99f);
            mZ = std::clamp(mZ, 0.01f, 0.99f);
            const float target = mX * 0.6f + mZ * 0.4f;
            mSmooth += (target - mSmooth) * (0.35f - shape * 0.3f);
            mControlCounter = controlSamples;
         }

         const float tremolo = 1.0f - depth * (0.55f + 0.45f * mSmooth);
         const float cutoff = std::clamp(filterBase * (0.4f + mZ * 1.8f), 30.0f, 16000.0f);
         const float filterCoefficient = 1.0f - std::exp(-2.0f * kPi * cutoff / static_cast<float>(mSampleRate));

         mFilterLeft += (inputs[0][i] * tremolo - mFilterLeft) * filterCoefficient;
         const float rightInput = numChannels > 1 ? inputs[1][i] : inputs[0][i];
         mFilterRight += (rightInput * tremolo - mFilterRight) * filterCoefficient;

         mTonePhase += toneIncrement;
         if (mTonePhase >= 1.0f)
            mTonePhase -= 1.0f;
         const float tone = std::sin(mTonePhase * kPi * 2.0f) * (0.08f + depth * 0.12f);
         const float pan = std::clamp((mY - 0.5f) * 2.0f * panAmount, -1.0f, 1.0f);
         const float leftGain = std::sqrt(0.5f * (1.0f - pan));
         const float rightGain = std::sqrt(0.5f * (1.0f + pan));

         const float dryLeft = inputs[0][i];
         const float dryRight = rightInput;
         const float wetLeft = mFilterLeft + tone * leftGain;
         const float wetRight = mFilterRight + tone * rightGain;
         outputs[0][i] = dryLeft * (1.0f - wetMix) + wetLeft * wetMix;
         if (numChannels > 1)
            outputs[1][i] = dryRight * (1.0f - wetMix) + wetRight * wetMix;
         for (int ch = 2; ch < numChannels; ++ch)
            outputs[ch][i] = inputs[ch][i] * (1.0f - wetMix) + (wetLeft + wetRight) * 0.5f * wetMix;

         --mControlCounter;
      }
   }

private:
   double mSampleRate{ 44100.0 };
   float mX{ 0.37f };
   float mY{ 0.61f };
   float mZ{ 0.83f };
   float mSmooth{ 0.5f };
   float mTonePhase{ 0.0f };
   int mControlCounter{ 0 };
   float mFilterLeft{ 0.0f };
   float mFilterRight{ 0.0f };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new ChaosLfo();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Хаос-LFO",
      "Логистические карты управляют фильтром, тремоло, панорамой и тоном",
      { "скорость", "хаос", "форма", "глубина", "фильтр", "панорама", "тон", "микс" }
   };
   return &metadata;
}
