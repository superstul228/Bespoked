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
//  DynamicModule.h
//  bespoke dynamic DSP module container
//

#pragma once

#include "IAudioProcessor.h"
#include "IDrawableModule.h"
#include "Slider.h"
#include "ClickButton.h"
#include "DropdownList.h"
#include "TextEntry.h"
#include "CustomModuleAPI.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class DynamicModule : public IAudioProcessor, public IDrawableModule, public IFloatSliderListener, public IButtonListener, public ITextEntryListener, public IDropdownListener
{
public:
   DynamicModule();
   ~DynamicModule() override;
   static IDrawableModule* Create() { return new DynamicModule(); }
   static bool AcceptsAudio() { return true; }
   static bool AcceptsNotes() { return false; }
   static bool AcceptsPulses() { return false; }

   void CreateUIControls() override;
   void Process(double time) override;
   void SetEnabled(bool enabled) override { mEnabled = enabled; }
   bool IsEnabled() const override { return mEnabled; }
   void Poll() override;

   //IFloatSliderListener
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override { }

   //IButtonListener
   void ButtonClicked(ClickButton* button, double time) override;

   //ITextEntryListener
   void TextEntryComplete(TextEntry* entry) override;

   //IDropdownListener
   void DropdownUpdated(DropdownList* list, int oldVal, double time) override;

   void LoadLayout(const ofxJSONElement& moduleInfo) override;
   void SetUpFromSaveData() override;

private:
   //IDrawableModule
   void DrawModule() override;

   void StartCompile();
   void ApplyCompiledLibrary(const std::string& path);
   void UnloadDsp();
   void RefreshPresetList();
   void SyncPresetSelection();
   void ApplyMetadataToControls();
   juce::StringArray BuildCompilerCommand(const juce::File& sourceFile, const juce::File& outputFile) const;

   struct CompileResult
   {
      bool ready{ false };
      bool success{ false };
      std::string log;
      std::string libraryPath;
   };

   std::mutex mDspMutex;
   CustomDSP* mDsp{ nullptr };
   CustomDSPCreateFn mCreateDSP{ nullptr };
   CustomDSPDestroyFn mDestroyDSP{ nullptr };
   std::unique_ptr<juce::DynamicLibrary> mDspLibrary;
   std::string mLoadedLibraryPath;

   std::thread mCompileThread;
   std::atomic<bool> mCompiling{ false };
   std::atomic<bool> mCompileAgain{ false };
   std::mutex mResultMutex;
   CompileResult mPendingResult;

   std::string mSourcePath;
   std::string mStatus{ "no DSP loaded" };
   std::string mLastLog;
   std::string mDspName{ "custom dsp" };
   std::string mDspDescription{ "select a module and press Compile & Reload" };
   std::array<std::string, 8> mParamNames{ "param 0", "param 1", "param 2", "param 3", "param 4", "param 5", "param 6", "param 7" };
   float mParams[8]{ 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
   FloatSlider* mParamSliders[8]{ };
   TextEntry* mSourcePathEntry{ nullptr };
   ClickButton* mBrowseButton{ nullptr };
   ClickButton* mCompileButton{ nullptr };
   DropdownList* mPresetDropdown{ nullptr };
   int mPresetIndex{ -1 };
   std::vector<std::string> mPresetPaths;
};
