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
//  bytebeat_synth.cpp
//  dynamicmodule preset: bytebeat synthesizer
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
   constexpr float kPi = 3.14159265358979323846f;
   constexpr int kFormulaCount = 7;

   uint32_t BytebeatFormula(int index, uint32_t t)
   {
      switch (index)
      {
         case 0: return t * (t >> 5 | t >> 8);
         case 1: return t * ((t >> 12 | t >> 8) & 63 & t >> 4);
         case 2: return (t >> 10 | t >> 3) * t;
         case 3: return t * (1 + (t >> 9 & t >> 13));
         case 4: return (t * 5 & t >> 7) | (t * 3 & t >> 10);
         case 5: return ((t >> 7) ^ t) * (t >> 3 | t >> 11);
         default: return (t >> 4) * ((t >> 9) ^ (t >> 2)) + (t >> 6);
      }
   }

   float SampleFormulaAt(int index, uint32_t t)
   {
      const float raw = static_cast<float>(BytebeatFormula(index, t) & 255u);
      return raw * (2.0f / 255.0f) - 1.0f;
   }
}

class BytebeatSynth : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mPhase = 0.0;
      mHeldLeft = 0.0f;
      mHeldRight = 0.0f;
      mHoldCounter = 0;
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      const float rateHz = 200.0f * std::pow(2.0f, params[0] * 7.0f);
      const float tone = 0.5f + params[2] * 2.0f;
      const float formulaPosition = params[1] * (kFormulaCount - 1);
      const int formulaA = std::min(kFormulaCount - 1, static_cast<int>(std::floor(formulaPosition)));
      const int formulaB = std::min(kFormulaCount - 1, formulaA + 1);
      const float morph = formulaPosition - formulaA;
      const float fold = 1.0f + params[3] * 9.0f;
      const int bits = 2 + std::min(6, static_cast<int>(params[4] * 7.0f));
      const float levels = static_cast<float>((1u << bits) - 1u);
      const int holdLength = 1 + static_cast<int>(params[5] * params[5] * 47.0f);
      const float dryMix = params[6];
      const float stereoOffset = params[7] * 96.0f;
      const float rateIncrement = rateHz * tone / static_cast<float>(mSampleRate);

      for (int i = 0; i < numSamples; ++i)
      {
         if (mHoldCounter <= 0)
         {
            const uint32_t t = static_cast<uint32_t>(mPhase);
            const float a = SampleFormulaAt(formulaA, t);
            const float b = SampleFormulaAt(formulaB, t);
            float mono = a + (b - a) * morph;
            mono = std::sin(mono * fold * kPi * 0.5f);

            const uint32_t rightT = t + 1u + static_cast<uint32_t>(stereoOffset);
            const float ra = SampleFormulaAt(formulaA, rightT);
            const float rb = SampleFormulaAt(formulaB, rightT);
            float right = ra + (rb - ra) * morph;
            right = std::sin(right * fold * kPi * 0.5f);

            mHeldLeft = std::floor(mono * levels + 0.5f) / levels;
            mHeldRight = std::floor(right * levels + 0.5f) / levels;
            mHoldCounter = holdLength;
         }

         const float dryLeft = inputs[0][i];
         const float dryRight = numChannels > 1 ? inputs[1][i] : dryLeft;
         const float generatedLeft = mHeldLeft * 0.42f;
         const float generatedRight = mHeldRight * 0.42f;

         outputs[0][i] = dryLeft * (1.0f - dryMix) + generatedLeft * dryMix;
         if (numChannels > 1)
            outputs[1][i] = dryRight * (1.0f - dryMix) + generatedRight * dryMix;
         for (int ch = 2; ch < numChannels; ++ch)
            outputs[ch][i] = inputs[ch][i] * (1.0f - dryMix) + generatedLeft * dryMix;

         mPhase += rateIncrement;
         if (mPhase > 4294967295.0)
            mPhase -= 4294967296.0;
         --mHoldCounter;
      }
   }

private:
   double mSampleRate{ 44100.0 };
   double mPhase{ 0.0 };
   float mHeldLeft{ 0.0f };
   float mHeldRight{ 0.0f };
   int mHoldCounter{ 0 };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new BytebeatSynth();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Bytebeat-синтез",
      "8-битные формулы, морфинг, фолдинг и прореживание",
      { "скорость", "формула", "тон", "фолдинг", "битность", "прореживание", "вход", "стерео" }
   };
   return &metadata;
}
