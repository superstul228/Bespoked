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
//  cellular_drone.cpp
//  dynamicmodule preset: cellular automaton drone
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
   constexpr float kPi = 3.14159265358979323846f;
   constexpr int kCellCount = 64;
   constexpr int kVoiceCount = 4;
   constexpr int kRules[] = { 30, 57, 90, 110, 150, 184 };

   float Oscillator(float phase, int waveform)
   {
      const float sine = std::sin(phase * kPi * 2.0f);
      const float triangle = 1.0f - 4.0f * std::fabs(phase - std::floor(phase + 0.5f));
      const float saw = 2.0f * phase - 1.0f;
      if (waveform == 0)
         return sine;
      if (waveform == 1)
         return triangle;
      return saw;
   }
}

class CellularDrone : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mRandomState = 0x51CA11u;
      mStepCounter = 0;
      mRule = 110;
      mFilterLeft = 0.0f;
      mFilterRight = 0.0f;
      for (int i = 0; i < kCellCount; ++i)
         mCells[i] = (NextRandom() < 0.42f) ? 1 : 0;
      for (int v = 0; v < kVoiceCount; ++v)
      {
         mPhase[v] = 0.0f;
         mMagnitude[v] = 0.0f;
         mTarget[v] = 0.0f;
      }
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      const int ruleIndex = std::min(5, static_cast<int>(params[1] * 6.0f));
      mRule = kRules[ruleIndex];
      const float root = 32.0f * std::pow(2.0f, params[0] * 4.5f);
      const float stepRate = 0.4f * std::pow(2.0f, params[3] * 6.5f);
      const int stepSamples = std::max(32, static_cast<int>(mSampleRate / stepRate));
      const float density = params[2];
      const float detune = params[4];
      const int waveform = params[5] < 0.34f ? 0 : (params[5] < 0.67f ? 1 : 2);
      const float cutoff = 80.0f * std::pow(2.0f, params[6] * 7.5f);
      const float filterCoefficient = 1.0f - std::exp(-2.0f * kPi * cutoff / static_cast<float>(mSampleRate));
      const float wetMix = params[7];

      for (int i = 0; i < numSamples; ++i)
      {
         if (mStepCounter <= 0)
         {
            Evolve();
            UpdateVoiceTargets(root, detune, density);
            mStepCounter = stepSamples;
         }

         float left = 0.0f;
         float right = 0.0f;
         for (int v = 0; v < kVoiceCount; ++v)
         {
            mMagnitude[v] += (mTarget[v] - mMagnitude[v]) * 0.0015f;
            const float ratio = v == 0 ? 1.0f : (v == 1 ? 1.5f : (v == 2 ? 2.0f : 3.0f));
            const float voiceFreq = root * ratio * (1.0f + detune * (v - 1.5f) * 0.02f);
            mPhase[v] += voiceFreq / static_cast<float>(mSampleRate);
            if (mPhase[v] >= 1.0f)
               mPhase[v] -= 1.0f;
            const float sample = Oscillator(mPhase[v], waveform) * mMagnitude[v] * 0.26f;
            const float pan = (v % 2 == 0) ? 0.32f : 0.68f;
            left += sample * (1.0f - pan);
            right += sample * pan;
         }

         mFilterLeft += (left - mFilterLeft) * filterCoefficient;
         mFilterRight += (right - mFilterRight) * filterCoefficient;

         const float dryLeft = inputs[0][i];
         const float dryRight = numChannels > 1 ? inputs[1][i] : dryLeft;
         outputs[0][i] = dryLeft * (1.0f - wetMix) + mFilterLeft * wetMix;
         if (numChannels > 1)
            outputs[1][i] = dryRight * (1.0f - wetMix) + mFilterRight * wetMix;
         for (int ch = 2; ch < numChannels; ++ch)
            outputs[ch][i] = inputs[ch][i] * (1.0f - wetMix) + (mFilterLeft + mFilterRight) * 0.5f * wetMix;

         --mStepCounter;
      }
   }

private:
   float NextRandom()
   {
      mRandomState ^= mRandomState << 13;
      mRandomState ^= mRandomState >> 17;
      mRandomState ^= mRandomState << 5;
      return static_cast<float>(mRandomState & 0xFFFFFFu) / 16777215.0f;
   }

   int ApplyRule(int left, int center, int right) const
   {
      const int index = (left << 2) | (center << 1) | right;
      return (mRule >> index) & 1;
   }

   void Evolve()
   {
      uint8_t next[kCellCount];
      for (int i = 0; i < kCellCount; ++i)
      {
         const int left = mCells[(i + kCellCount - 1) % kCellCount];
         const int right = mCells[(i + 1) % kCellCount];
         next[i] = static_cast<uint8_t>(ApplyRule(left, mCells[i], right));
      }
      for (int i = 0; i < kCellCount; ++i)
         mCells[i] = next[i];

      if (NextRandom() < 0.35f)
      {
         const int cell = std::min(kCellCount - 1, static_cast<int>(NextRandom() * kCellCount));
         mCells[cell] ^= 1;
      }
   }

   void UpdateVoiceTargets(float root, float detune, float density)
   {
      for (int v = 0; v < kVoiceCount; ++v)
      {
         int live = 0;
         const int begin = v * (kCellCount / kVoiceCount);
         const int end = begin + (kCellCount / kVoiceCount);
         for (int i = begin; i < end; ++i)
            live += mCells[i];

         const float activity = static_cast<float>(live) / static_cast<float>(kCellCount / kVoiceCount);
         mTarget[v] = (0.08f + activity * 0.92f) * (0.35f + density * 0.65f);
      }

      if (detune > 0.9f)
      {
         mTarget[1] *= 0.7f + 0.3f * std::sin(root * 0.01f);
         mTarget[3] *= 0.6f + 0.4f * std::cos(root * 0.013f);
      }
   }

   double mSampleRate{ 44100.0 };
   uint32_t mRandomState{ 0x51CA11u };
   uint8_t mCells[kCellCount]{ };
   int mStepCounter{ 0 };
   int mRule{ 110 };
   float mPhase[kVoiceCount]{ };
   float mMagnitude[kVoiceCount]{ };
   float mTarget[kVoiceCount]{ };
   float mFilterLeft{ 0.0f };
   float mFilterRight{ 0.0f };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new CellularDrone();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Клеточный дрон",
      "Клеточный автомат управляет четырьмя дроновыми голосами",
      { "корень", "правило", "плотность", "скорость", "расстройка", "тембр", "фильтр", "микс" }
   };
   return &metadata;
}
