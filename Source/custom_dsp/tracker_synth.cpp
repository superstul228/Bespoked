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
//  tracker_synth.cpp
//  dynamicmodule preset: four-channel tracker with pulse, triangle, FM and LFSR noise
//

#include "CustomModuleAPI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
   constexpr float kPi = 3.14159265358979323846f;
   constexpr int kChannels = 4;
   constexpr int kPatternCount = 4;
   constexpr int kRowCount = 32;
   constexpr int kEmptyNote = -128;
   constexpr int kNoEffect = 0xFF;

   struct Cell
   {
      int8_t note{ kEmptyNote };
      uint8_t instrument{ 0 };
      uint8_t effect{ kNoEffect };
      uint8_t value{ 0 };
   };

   struct Voice
   {
      float baseFrequency{ 0.0f };
      float phase{ 0.0f };
      float modPhase{ 0.0f };
      float noisePhase{ 0.0f };
      float envelope{ 0.0f };
      float envelopeMultiplier{ 0.9999f };
      float volume{ 0.72f };
      float slide{ 0.0f };
      int instrument{ 0 };
      int arpX{ 0 };
      int arpY{ 0 };
      int retrigger{ 0 };
      int retriggerCounter{ 0 };
      uint32_t lfsr{ 0x1D2Bu };
      bool active{ false };
   };
}

class TrackerSynth : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
      mPatternLengths[0] = 16;
      mPatternLengths[1] = 32;
      mPatternLengths[2] = 16;
      mPatternLengths[3] = 32;
      mCurrentPattern = -1;
      mRow = -1;
      mSamplesUntilRow = -1.0f;
      mSubTickCounter = 0;
      mSubTickLength = 1;
      mArpTick = 0;
      mRandomState = 0x5EED1234u;
      mDcInputLeft = 0.0f;
      mDcInputRight = 0.0f;
      mDcOutputLeft = 0.0f;
      mDcOutputRight = 0.0f;
      BuildPatterns();
      (void)bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      (void)inputs;
      const float bpm = 40.0f + params[0] * 180.0f;
      const int requestedPattern = std::clamp(static_cast<int>(params[1] * 4.0f), 0, kPatternCount - 1);
      const float swing = params[2];
      const int transpose = static_cast<int>(std::lround((params[3] - 0.5f) * 24.0f));
      const float glitchProbability = params[4];
      const float pulseWidth = 0.05f + params[5] * 0.45f;
      const int bits = 2 + static_cast<int>(params[6] * 10.0f);
      const float levels = static_cast<float>((1u << std::min(bits, 15)) - 1u);
      const float masterVolume = params[7];

      if (requestedPattern != mCurrentPattern)
      {
         mCurrentPattern = requestedPattern;
         mRow = -1;
         mSamplesUntilRow = -1.0f;
      }

      const int patternLength = mPatternLengths[mCurrentPattern];
      const float baseRowSamples = static_cast<float>(mSampleRate) * 60.0f / bpm / 4.0f;

      for (int i = 0; i < numSamples; ++i)
      {
         if (mSamplesUntilRow <= 0.0f)
         {
            TriggerNextRow(patternLength, baseRowSamples, swing, transpose, glitchProbability);
         }

         if (--mSubTickCounter <= 0)
         {
            mSubTickCounter = mSubTickLength;
            mArpTick = (mArpTick + 1) % 3;
            for (auto& voice : mVoices)
            {
               if (voice.active && voice.retrigger > 0)
               {
                  if (++voice.retriggerCounter >= voice.retrigger)
                  {
                     voice.retriggerCounter = 0;
                     voice.envelope = 1.0f;
                     voice.phase = 0.0f;
                     voice.modPhase = 0.0f;
                  }
               }
            }
         }

         float left = 0.0f;
         float right = 0.0f;
         static constexpr float kPan[kChannels] = { -0.08f, -0.55f, 0.55f, 0.08f };

         for (int ch = 0; ch < kChannels; ++ch)
         {
            Voice& voice = mVoices[ch];
            if (!voice.active || voice.envelope < 0.0001f)
               continue;

            const int arpSemitones = mArpTick == 1 ? voice.arpX : (mArpTick == 2 ? voice.arpY : 0);
            const float frequency = voice.baseFrequency * std::pow(2.0f, static_cast<float>(arpSemitones) / 12.0f);
            const float phaseIncrement = frequency / static_cast<float>(mSampleRate);
            float sample = 0.0f;

            switch (voice.instrument)
            {
               case 0:
                  voice.phase += phaseIncrement;
                  if (voice.phase >= 1.0f)
                     voice.phase -= 1.0f;
                  sample = voice.phase < pulseWidth ? 1.0f : -1.0f;
                  break;

               case 1:
                  voice.phase += phaseIncrement;
                  if (voice.phase >= 1.0f)
                     voice.phase -= 1.0f;
                  sample = 1.0f - 4.0f * std::fabs(voice.phase - 0.5f);
                  break;

               case 2:
                  voice.phase += phaseIncrement;
                  if (voice.phase >= 1.0f)
                     voice.phase -= 1.0f;
                  voice.modPhase += phaseIncrement * 2.0f;
                  if (voice.modPhase >= 1.0f)
                     voice.modPhase -= 1.0f;
                  sample = std::sin((voice.phase + std::sin(voice.modPhase * kPi * 2.0f) * 0.32f) * kPi * 2.0f);
                  break;

               default:
                  voice.noisePhase += std::max(20.0f, frequency * 2.0f) / static_cast<float>(mSampleRate);
                  if (voice.noisePhase >= 1.0f)
                  {
                     voice.noisePhase -= 1.0f;
                     voice.lfsr = (voice.lfsr >> 1) ^ ((0u - (voice.lfsr & 1u)) & 0x7FFFu);
                     if (voice.lfsr == 0)
                        voice.lfsr = 0x1D2Bu;
                  }
                  sample = (voice.lfsr & 1u) ? 0.8f : -0.8f;
                  break;
            }

            sample *= voice.envelope * voice.volume;
            voice.envelope *= voice.envelopeMultiplier;

            const float pan = kPan[ch];
            const float leftGain = std::sqrt(0.5f * (1.0f - pan));
            const float rightGain = std::sqrt(0.5f * (1.0f + pan));
            left += sample * leftGain;
            right += sample * rightGain;
         }

         left = std::floor(left * levels + 0.5f) / levels;
         right = std::floor(right * levels + 0.5f) / levels;

         const float dcLeft = left - mDcInputLeft + 0.995f * mDcOutputLeft;
         mDcInputLeft = left;
         mDcOutputLeft = dcLeft;
         const float dcRight = right - mDcInputRight + 0.995f * mDcOutputRight;
         mDcInputRight = right;
         mDcOutputRight = dcRight;

         outputs[0][i] = std::tanh(dcLeft * 1.2f * masterVolume);
         if (numChannels > 1)
            outputs[1][i] = std::tanh(dcRight * 1.2f * masterVolume);
         for (int ch = 2; ch < numChannels; ++ch)
            outputs[ch][i] = outputs[ch % 2][i];

         mSamplesUntilRow -= 1.0f;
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

   void SetCell(int pattern, int row, int channel, int note, int instrument, int effect, int value)
   {
      Cell& cell = mPatterns[pattern][row][channel];
      cell.note = static_cast<int8_t>(note);
      cell.instrument = static_cast<uint8_t>(instrument);
      cell.effect = static_cast<uint8_t>(effect);
      cell.value = static_cast<uint8_t>(value);
   }

   void TriggerNote(Voice& voice, int midiNote, int instrument, int transpose)
   {
      const int transposed = std::clamp(midiNote + transpose, 12, 108);
      voice.baseFrequency = 440.0f * std::pow(2.0f, static_cast<float>(transposed - 69) / 12.0f);
      voice.phase = 0.0f;
      voice.modPhase = 0.0f;
      voice.noisePhase = 0.0f;
      voice.envelope = 1.0f;
      voice.instrument = instrument;
      voice.slide = 0.0f;
      voice.arpX = 0;
      voice.arpY = 0;
      voice.retrigger = 0;
      voice.retriggerCounter = 0;
      voice.active = true;
      voice.lfsr = 0x1D2Bu + static_cast<uint32_t>(transposed * 37);

      switch (instrument)
      {
         case 0: voice.envelopeMultiplier = std::exp(-1.0f / (static_cast<float>(mSampleRate) * 0.11f)); break;
         case 1: voice.envelopeMultiplier = std::exp(-1.0f / (static_cast<float>(mSampleRate) * 0.55f)); break;
         case 2: voice.envelopeMultiplier = std::exp(-1.0f / (static_cast<float>(mSampleRate) * 0.22f)); break;
         default: voice.envelopeMultiplier = std::exp(-1.0f / (static_cast<float>(mSampleRate) * 0.045f)); break;
      }
   }

   void TriggerNextRow(int patternLength, float baseRowSamples, float swing, int transpose, float glitchProbability)
   {
      mRow = (mRow + 1) % patternLength;
      const float swingScale = (mRow % 2 == 0) ? (1.0f + swing * 0.24f) : (1.0f - swing * 0.24f);
      const float rowSamples = std::max(16.0f, baseRowSamples * swingScale);
      mSamplesUntilRow += rowSamples;
      mSubTickLength = std::max(1, static_cast<int>(rowSamples / 6.0f));
      mSubTickCounter = mSubTickLength;
      mArpTick = 0;

      for (int ch = 0; ch < kChannels; ++ch)
      {
         Voice& voice = mVoices[ch];

         if (voice.active && voice.slide != 0.0f)
         {
            voice.baseFrequency *= std::pow(2.0f, voice.slide / 12.0f);
            voice.baseFrequency = std::clamp(voice.baseFrequency, 20.0f, 14000.0f);
         }

         Cell cell = mPatterns[mCurrentPattern][mRow][ch];
         if (cell.note >= 0 && NextRandom() < glitchProbability * 0.3f)
            cell.note = static_cast<int8_t>(std::clamp(cell.note + static_cast<int>(NextRandom() * 13.0f) - 6, 12, 108));
         if (cell.note < 0 && cell.effect == kNoEffect && NextRandom() < glitchProbability * 0.08f)
         {
            cell.effect = static_cast<uint8_t>(NextRandom() < 0.5f ? 0x01 : 0x02);
            cell.value = static_cast<uint8_t>(4 + NextRandom() * 20.0f);
         }

         if (cell.note >= 0)
            TriggerNote(voice, cell.note, cell.instrument, transpose);

         switch (cell.effect)
         {
            case 0x00:
               voice.arpX = cell.value >> 4;
               voice.arpY = cell.value & 0x0F;
               break;
            case 0x01:
               voice.slide = static_cast<float>(cell.value) / 32.0f;
               break;
            case 0x02:
               voice.slide = -static_cast<float>(cell.value) / 32.0f;
               break;
            case 0x0C:
               voice.volume = static_cast<float>(cell.value) / 64.0f;
               break;
            case 0x0E:
               voice.retrigger = std::max(1, static_cast<int>(cell.value));
               voice.retriggerCounter = 0;
               break;
            default:
               break;
         }
      }
   }

   void BuildPatterns()
   {
      for (auto& pattern : mPatterns)
         for (auto& row : pattern)
            for (auto& cell : row)
               cell = Cell();

      static constexpr int kArpNotes[8] = { 57, 60, 64, 67, 69, 67, 64, 60 };
      static constexpr int kMelody[16] = { 69, 72, 76, 74, 72, 69, 67, 64, 69, 72, 79, 76, 74, 72, 69, 67 };
      static constexpr int kGlitchNotes[16] = { 45, 48, 52, 55, 57, 60, 64, 67, 64, 60, 57, 55, 52, 48, 45, 43 };

      for (int r = 0; r < 16; ++r)
      {
         const int bass = (r % 4 == 0) ? 33 : ((r % 8 == 6) ? 43 : ((r % 8 == 4) ? 40 : ((r % 8 == 2) ? 36 : -1)));
         SetCell(0, r, 0, bass, 1, kNoEffect, 0);
         if (r % 2 == 0)
            SetCell(0, r, 1, kArpNotes[r / 2], 0, 0x00, 0x37);
         SetCell(0, r, 3, (r % 4 == 0) ? 60 : -1, 3, (r % 2 == 0) ? 0x0E : kNoEffect, 3);
      }
      SetCell(0, 0, 2, 45, 1, 0x0C, 0x24);
      SetCell(0, 4, 2, 41, 1, 0x0C, 0x20);
      SetCell(0, 8, 2, 48, 1, 0x0C, 0x22);
      SetCell(0, 12, 2, 43, 1, 0x0C, 0x20);
      SetCell(0, 0, 3, 60, 3, 0x0C, 0x18);

      static constexpr int kBassOne[32] = { 33, -1, 33, -1, 36, -1, 33, -1, 40, -1, 40, -1, 43, -1, 36, -1,
                                            33, -1, 33, -1, 36, -1, 43, -1, 45, -1, 43, -1, 36, -1, 33, -1 };
      for (int r = 0; r < 32; ++r)
      {
         SetCell(1, r, 0, kBassOne[r], 1, kNoEffect, 0);
         if (r % 2 == 0)
         {
            int effect = kNoEffect;
            int value = 0;
            if (r == 8 || r == 9)
            {
               effect = 0x01;
               value = 2;
            }
            else if (r == 24)
            {
               effect = 0x02;
               value = 2;
            }
            else if (r % 6 == 0)
            {
               effect = 0x00;
               value = 0x37;
            }
            SetCell(1, r, 1, kMelody[(r / 2) % 16], 0, effect, value);
         }
         SetCell(1, r, 3, (r % 2 == 0) ? 60 : -1, 3, (r % 2 == 0) ? 0x0E : kNoEffect, (r % 8 < 4) ? 3 : 1);
      }
      SetCell(1, 0, 2, 45, 1, 0x0C, 0x1C);
      SetCell(1, 8, 2, 41, 1, 0x0C, 0x18);
      SetCell(1, 16, 2, 48, 1, 0x0C, 0x1C);
      SetCell(1, 24, 2, 43, 1, 0x0C, 0x18);

      static constexpr int kFmBass[16] = { 33, 33, -1, 40, 36, 36, -1, 43, 33, 33, -1, 40, 45, 43, 40, 36 };
      for (int r = 0; r < 16; ++r)
      {
         SetCell(2, r, 0, kFmBass[r], 2, (r == 5 || r == 13) ? 0x02 : kNoEffect, 3);
         SetCell(2, r, 1, (r % 4 == 0) ? kArpNotes[(r / 4) % 8] : -1, 0, 0x00, 0x47);
         SetCell(2, r, 3, (r % 2 == 0) ? 60 : -1, 3, 0x0E, (r % 4 == 0) ? 1 : 3);
      }
      SetCell(2, 0, 2, 45, 1, 0x0C, 0x20);
      SetCell(2, 8, 2, 48, 1, 0x0C, 0x20);
      SetCell(2, 0, 3, 60, 3, 0x0C, 0x16);

      for (int r = 0; r < 32; ++r)
      {
         SetCell(3, r, 0, (r % 8 == 0) ? 33 : ((r % 8 == 4) ? 36 : -1), 2, (r % 16 == 8) ? 0x01 : kNoEffect, 6);
         if (r % 2 == 0)
            SetCell(3, r, 1, kGlitchNotes[(r / 2) % 16], 0, (r % 10 == 0) ? 0x00 : kNoEffect, 0x25);
         if (r % 4 == 0)
            SetCell(3, r, 2, (r % 8 == 0) ? 45 : 41, 1, 0x0C, 0x1A);
         SetCell(3, r, 3, (r % 4 == 0) ? 60 : -1, 3, (r % 4 == 0) ? 0x0E : kNoEffect, (r % 8 == 0) ? 1 : 4);
      }
      SetCell(3, 0, 3, 60, 3, 0x0C, 0x18);
   }

   double mSampleRate{ 44100.0 };
   Cell mPatterns[kPatternCount][kRowCount][kChannels];
   int mPatternLengths[kPatternCount]{ };
   Voice mVoices[kChannels];
   int mCurrentPattern{ -1 };
   int mRow{ -1 };
   float mSamplesUntilRow{ -1.0f };
   int mSubTickCounter{ 0 };
   int mSubTickLength{ 1 };
   int mArpTick{ 0 };
   uint32_t mRandomState{ 0x5EED1234u };
   float mDcInputLeft{ 0.0f };
   float mDcInputRight{ 0.0f };
   float mDcOutputLeft{ 0.0f };
   float mDcOutputRight{ 0.0f };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new TrackerSynth();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Трекер-синтез",
      "4 канала: pulse, triangle, FM и LFSR-шум; арпеджио, слайды и ретриггер",
      { "темп", "паттерн", "свинг", "транспонирование", "глитч", "ШИМ", "биткраш", "громкость" }
   };
   return &metadata;
}
