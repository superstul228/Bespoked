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
//  CustomModuleAPI.h
//  bespoke dynamic DSP module contract
//
//  A custom module .cpp only needs to include this header, subclass CustomDSP,
//  and provide the two factory functions below. It is compiled into a shared
//  library by DynamicModule at runtime.
//

#pragma once

//this macro is set by DynamicModule's compiler command, so the factory symbols
//are exported from the custom .so/.dll but stay ordinary declarations in the app
#if defined(_WIN32) && defined(CUSTOM_DSP_PLUGIN_BUILD)
#define CUSTOM_DSP_API __declspec(dllexport)
#else
#define CUSTOM_DSP_API
#endif

struct CustomDSP
{
   virtual ~CustomDSP() = default;

   //called once whenever a freshly compiled instance is loaded
   virtual void Init(double sampleRate, int bufferSize) = 0;

   //inputs and outputs have numChannels pointers, each with numSamples floats.
   //outputs may alias inputs, so reading a sample before overwriting it is safe.
   //params points at the eight values controlled by the module's sliders.
   virtual void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) = 0;
};

//optional display metadata. A module can export GetDSPMetadata() to name itself
//and label all eight sliders. The host copies every string before unloading the
//module, so the returned pointers only need to live as long as the library.
struct DSPMetadata
{
   const char* name;
   const char* description;
   const char* paramNames[8];
};

using CustomDSPCreateFn = CustomDSP* (*)();
using CustomDSPDestroyFn = void (*)(CustomDSP*);
using CustomDSPMetadataFn = const DSPMetadata* (*)();

extern "C" {
CUSTOM_DSP_API CustomDSP* CreateDSP();
CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp);
CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata();
}
