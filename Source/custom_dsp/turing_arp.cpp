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
//  turing_arp.cpp
//  dynamicmodule preset: turing machine arpeggiator and synth voice
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace
{
   constexpr float kPi = 3.14159265358979323846f;
   constexpr int kScale[] = { 0, 3, 5, 7, 10 };
}

class TuringArp : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mRegister = 0xACE1u;
      mRandomState = 0x7A1234u;
      mStepCounter = 0;
      mPhase = 0.0f;
      mFrequency = 220.0f;
      mEnvelope = 0.0f;
      mGateSamples = 0;
      mDelayLength = std::max(256, static_cast<int>(mSampleRate * 2.5));
      mDelayLeft.assign(mDelayLength, 0.0f);
      mDelayRight.assign(mDelayLength, 0.0f);
      mDelayWrite = 0;
      mFilterLeft = 0.0f;
      mFilterRight = 0.0f;
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      (void)inputs;
      const float bpm = 40.0f + params[0] * 180.0f;
      const int sequenceLength = std::clamp(4 + static_cast<int>(params[1] * 28.0f), 4, 32);
      const int octaveRange = 1 + static_cast<int>(params[2] * 3.0f);
      const float mutation = params[3] * 0.22f;
      const int waveform = params[4] < 0.34f ? 0 : (params[4] < 0.67f ? 1 : 2);
      const float cutoff = 150.0f * std::pow(2.0f, params[5] * 7.0f);
      const float filterCoefficient = 1.0f - std::exp(-2.0f * kPi * cutoff / static_cast<float>(mSampleRate));
      const float echo = params[6] * 0.78f;
      const float volume = params[7];
      const int stepSamples = std::max(1, static_cast<int>(mSampleRate * 60.0 / bpm / 4.0));
      const int delaySamples = std::max(1, std::min(mDelayLength - 1, stepSamples * 3));
      const float gateEnvelope = std::exp(-1.0f / (static_cast<float>(mSampleRate) * 0.14f));

      for (int i = 0; i < numSamples; ++i)
      {
         if (mStepCounter <= 0)
         {
            StepSequence(sequenceLength, octaveRange, mutation, stepSamples);
            mStepCounter = stepSamples;
            mGateSamples = std::max(1, static_cast<int>(stepSamples * 0.62f));
         }

         if (mGateSamples <= 0)
            mEnvelope *= gateEnvelope;
         else
            --mGateSamples;

         mPhase += mFrequency / static_cast<float>(mSampleRate);
         if (mPhase >= 1.0f)
            mPhase -= 1.0f;

         const float sine = std::sin(mPhase * kPi * 2.0f);
         const float triangle = 1.0f - 4.0f * std::fabs(mPhase - 0.5f);
         const float saw = 2.0f * mPhase - 1.0f;
         float oscillator = waveform == 0 ? sine : (waveform == 1 ? triangle : saw);
         oscillator *= mEnvelope;

         mFilterLeft += (oscillator - mFilterLeft) * filterCoefficient;
         mFilterRight += (oscillator - mFilterRight) * filterCoefficient;

         const int readIndex = (mDelayWrite - delaySamples + mDelayLength) % mDelayLength;
         const float delayLeft = mDelayLeft[readIndex];
         const float delayRight = mDelayRight[readIndex];
         const float wetLeft = mFilterLeft + delayRight * echo;
         const float wetRight = mFilterRight + delayLeft * echo;
         mDelayLeft[mDelayWrite] = mFilterLeft + delayRight * echo * 0.64f;
         mDelayRight[mDelayWrite] = mFilterRight + delayLeft * echo * 0.64f;
         mDelayWrite = (mDelayWrite + 1) % mDelayLength;

         outputs[0][i] = std::tanh(wetLeft * 0.5f * volume);
         if (numChannels > 1)
            outputs[1][i] = std::tanh(wetRight * 0.5f * volume);
         for (int ch = 2; ch < numChannels; ++ch)
            outputs[ch][i] = outputs[ch % 2][i];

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

   void StepSequence(int sequenceLength, int octaveRange, float mutation, int stepSamples)
   {
      const uint32_t mask = sequenceLength >= 32 ? 0xFFFFFFFFu : ((1u << sequenceLength) - 1u);
      const uint32_t feedback = ((mRegister >> 0) ^ (mRegister >> 2) ^ (mRegister >> 3) ^ (mRegister >> 5)) & 1u;
      mRegister = ((mRegister << 1) | feedback) & mask;
      if (mRegister == 0)
         mRegister = 1;

      if (NextRandom() < mutation)
         mRegister ^= 1u << static_cast<uint32_t>(NextRandom() * sequenceLength);

      const int degree = static_cast<int>(mRegister % 5u);
      const int octave = static_cast<int>((mRegister >> 5) % static_cast<uint32_t>(octaveRange));
      const int semitone = kScale[degree] + octave * 12;
      mFrequency = 65.406f * std::pow(2.0f, static_cast<float>(semitone) / 12.0f);
      mPhase = 0.0f;
      mEnvelope = 1.0f;
      mGateSamples = std::max(1, static_cast<int>(stepSamples * 0.62f));
   }

   double mSampleRate{ 44100.0 };
   uint32_t mRegister{ 0xACE1u };
   uint32_t mRandomState{ 0x7A1234u };
   int mStepCounter{ 0 };
   float mPhase{ 0.0f };
   float mFrequency{ 220.0f };
   float mEnvelope{ 0.0f };
   int mGateSamples{ 0 };
   std::vector<float> mDelayLeft;
   std::vector<float> mDelayRight;
   int mDelayLength{ 0 };
   int mDelayWrite{ 0 };
   float mFilterLeft{ 0.0f };
   float mFilterRight{ 0.0f };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new TuringArp();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Turing-арп",
      "Сдвиговый регистр, пентатоника, синтез и синхронное эхо",
      { "темп", "длина", "диапазон", "мутация", "форма", "фильтр", "эхо", "громкость" }
   };
   return &metadata;
}
