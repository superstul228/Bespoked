//
//  test_custom_dsp.cpp
//
//  Example source for the dynamicmodule. Include this file in the module's
//  source field, or keep the default path, then press "Compile & Reload".
//
//  This is a simple tanh saturator:
//    param 0: drive (0 = clean, 1 = heavily saturated)
//    param 1: dry/wet mix
//

#include "CustomModuleAPI.h"

#include <cmath>

class TestSaturator : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override
   {
      mSampleRate = sampleRate;
      mBufferSize = bufferSize;
   }

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      const float drive = 1.0f + params[0] * 24.0f;
      const float mix = params[1];
      const float makeup = 1.0f / std::tanh(drive);

      for (int ch = 0; ch < numChannels; ++ch)
      {
         for (int i = 0; i < numSamples; ++i)
         {
            const float dry = inputs[ch][i];
            const float wet = std::tanh(dry * drive) * makeup;
            outputs[ch][i] = dry + (wet - dry) * mix;
         }
      }
   }

private:
   double mSampleRate{ 44100.0 };
   int mBufferSize{ 512 };
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP()
{
   return new TestSaturator();
}

extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp)
{
   delete dsp;
}

extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "Test Saturator",
      "Пример динамического модуля: мягкая сатурация tanh",
      { "драйв", "микс", "param 2", "param 3", "param 4", "param 5", "param 6", "param 7" }
   };
   return &metadata;
}
