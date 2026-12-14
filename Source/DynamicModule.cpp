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
//  DynamicModule.cpp
//  bespoke dynamic DSP module container
//

#include "DynamicModule.h"
#include "ModularSynth.h"
#include "SaveTarget.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace
{
   constexpr const char* kDefaultSourceFile = "test_custom_dsp.cpp";
   constexpr std::size_t kMaxMetadataTextLength = 512;

   std::atomic<int> sBuildCounter{ 0 };

   std::string CopyMetadataString(const char* value, std::size_t maxLength = kMaxMetadataTextLength)
   {
      if (value == nullptr)
         return { };

      std::string result(value);
      if (result.size() > maxLength)
         result.resize(maxLength);
      return result;
   }

   juce::File GetSourceDirectory()
   {
#ifdef BESPOKE_DYNAMIC_MODULE_SOURCE_DIR
      return juce::File(BESPOKE_DYNAMIC_MODULE_SOURCE_DIR);
#else
      return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
#endif
   }

   juce::File GetBundledModuleDirectory()
   {
      const juce::File executableDir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
      const juce::File besideBinary = executableDir.getChildFile("dynamic_modules");
      if (besideBinary.isDirectory())
         return besideBinary;

#if JUCE_LINUX
      const juce::File installed = executableDir.getChildFile("../share/BespokeSynth/dynamic_modules");
      if (installed.isDirectory())
         return installed;
#endif

      return besideBinary;
   }

   juce::String GetCompilerPath()
   {
      const juce::String override = juce::SystemStats::getEnvironmentVariable("BESPOKE_DYNAMIC_MODULE_COMPILER", juce::String()).trim();
      if (override.isNotEmpty())
         return override;

#ifdef BESPOKE_DYNAMIC_MODULE_COMPILER
      const juce::File configuredCompiler(BESPOKE_DYNAMIC_MODULE_COMPILER);
      if (configuredCompiler.existsAsFile())
         return configuredCompiler.getFullPathName();
#endif

#if JUCE_WINDOWS
      return "cl.exe";
#else
      return "c++";
#endif
   }

   juce::String GetCxxStandard()
   {
#ifdef BESPOKE_DYNAMIC_MODULE_CXX_STANDARD
      return BESPOKE_DYNAMIC_MODULE_CXX_STANDARD;
#else
      return "17";
#endif
   }

   juce::String GetLibraryExtension()
   {
#if JUCE_WINDOWS
      return ".dll";
#elif JUCE_MAC
      return ".dylib";
#else
      return ".so";
#endif
   }

   juce::String GetDefaultSourcePath()
   {
      const juce::File sourceCandidate = GetSourceDirectory().getChildFile(kDefaultSourceFile);
      if (sourceCandidate.existsAsFile())
         return sourceCandidate.getFullPathName();

      const juce::File bundledCandidate = GetBundledModuleDirectory().getChildFile(kDefaultSourceFile);
      if (bundledCandidate.existsAsFile())
         return bundledCandidate.getFullPathName();

      return sourceCandidate.getFullPathName();
   }

   std::vector<juce::File> FindPresetSources()
   {
      std::vector<juce::File> result;

      const auto addDirectory = [&result](const juce::File& directory)
      {
         if (!directory.isDirectory())
            return;

         juce::Array<juce::File> files;
         directory.findChildFiles(files, juce::File::findFiles, false, "*.cpp");
         for (const auto& file : files)
         {
            const bool alreadyAdded = std::any_of(result.begin(), result.end(), [&file](const juce::File& existing)
                                                  {
                                                     return existing.getFileName() == file.getFileName();
                                                  });
            if (!alreadyAdded)
               result.push_back(file);
         }
      };

      addDirectory(GetSourceDirectory().getChildFile("custom_dsp"));
      addDirectory(GetBundledModuleDirectory().getChildFile("custom_dsp"));

      std::sort(result.begin(), result.end(), [](const juce::File& a, const juce::File& b)
                {
                   return a.getFileName().compareIgnoreCase(b.getFileName()) < 0;
                });

      return result;
   }
}

DynamicModule::DynamicModule()
: IAudioProcessor(gBufferSize)
, IDrawableModule(520, 380)
{
   mSourcePath = GetDefaultSourcePath().toStdString();
}

DynamicModule::~DynamicModule()
{
   if (mCompileThread.joinable())
      mCompileThread.join();

   std::string pathToDelete;
   {
      std::lock_guard<std::mutex> lock(mDspMutex);
      pathToDelete = mLoadedLibraryPath;
      UnloadDsp();
      mLoadedLibraryPath.clear();
   }

   if (!pathToDelete.empty())
      juce::File(pathToDelete).deleteFile();
}

void DynamicModule::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   mSourcePathEntry = new TextEntry(this, "source", 5, 5, 34, &mSourcePath);
   mSourcePathEntry->SetOverrideWidth(300);
   mSourcePathEntry->DrawLabel(false);

   mBrowseButton = new ClickButton(this, "browse", 310, 5);
   mBrowseButton->SetDimensions(55, 15);

   mCompileButton = new ClickButton(this, "Compile & Reload", 370, 5);
   mCompileButton->SetDimensions(145, 15);

   mPresetDropdown = new DropdownList(this, "preset", 5, 28, &mPresetIndex);
   mPresetDropdown->SetDimensions(245, 15);
   mPresetDropdown->SetUnknownItemString("custom source");
   RefreshPresetList();
   SyncPresetSelection();

   for (int i = 0; i < 8; ++i)
   {
      const int x = 5 + (i % 2) * 255;
      const int y = 88 + (i / 2) * 20;
      const std::string label = "param " + ofToString(i);
      mParamSliders[i] = new FloatSlider(this, label.c_str(), x, y, 245, 15, &mParams[i], 0, 1, 3);
   }
}

void DynamicModule::Process(double time)
{
   IAudioReceiver* target = GetTarget();
   if (target == nullptr)
      return;

   ComputeSliders(0);
   SyncBuffers();

   const int bufferSize = GetBuffer()->BufferSize();
   const int numChannels = std::min(GetBuffer()->NumActiveChannels(), ChannelBuffer::kMaxNumChannels);
   ChannelBuffer* out = target->GetBuffer();

   std::unique_lock<std::mutex> lock(mDspMutex, std::try_to_lock);
   if (!lock.owns_lock())
   {
      //the reload is swapping the DSP right now, so contribute silence for this buffer
      GetBuffer()->Reset();
      return;
   }

   if (!mEnabled || mDsp == nullptr)
   {
      for (int ch = 0; ch < numChannels; ++ch)
      {
         Add(out->GetChannel(ch), GetBuffer()->GetChannel(ch), bufferSize);
         GetVizBuffer()->WriteChunk(GetBuffer()->GetChannel(ch), bufferSize, ch);
      }
      GetBuffer()->Reset();
      return;
   }

   float* inputs[ChannelBuffer::kMaxNumChannels]{ };
   float* outputs[ChannelBuffer::kMaxNumChannels]{ };
   for (int ch = 0; ch < numChannels; ++ch)
   {
      inputs[ch] = GetBuffer()->GetChannel(ch);
      outputs[ch] = inputs[ch];
   }

   mDsp->Process(inputs, outputs, numChannels, bufferSize, mParams);

   for (int ch = 0; ch < numChannels; ++ch)
   {
      Add(out->GetChannel(ch), inputs[ch], bufferSize);
      GetVizBuffer()->WriteChunk(inputs[ch], bufferSize, ch);
   }

   GetBuffer()->Reset();
}

void DynamicModule::DrawModule()
{
   if (Minimized() || IsVisible() == false)
      return;

   if (mSourcePathEntry != nullptr)
      mSourcePathEntry->Draw();
   if (mBrowseButton != nullptr)
      mBrowseButton->Draw();
   if (mCompileButton != nullptr)
      mCompileButton->Draw();
   if (mPresetDropdown != nullptr)
      mPresetDropdown->Draw();

   for (auto* slider : mParamSliders)
   {
      if (slider != nullptr)
         slider->Draw();
   }

   ofPushStyle();
   ofSetColor(mDsp != nullptr ? 130 : 255, mDsp != nullptr ? 210 : 190, 255, (int)gModuleDrawAlpha);
   DrawTextBold(mDspName, 5, 58, 15);

   ofSetColor(200, 200, 200, (int)gModuleDrawAlpha);
   DrawTextNormal(mDspDescription, 5, 74, 11);

   ofSetColor(mDsp != nullptr ? 140 : 255, mDsp != nullptr ? 230 : 170, 140, (int)gModuleDrawAlpha);
   DrawTextNormal(mStatus, 5, 174);

   std::string log = mLastLog;
   if (log.empty())
      log = mCompiling ? "compiler is running..." : "compiler output will appear here";

   const size_t kMaxLogCharacters = 6000;
   if (log.size() > kMaxLogCharacters)
      log = "... output truncated ...\n" + log.substr(log.size() - kMaxLogCharacters);

   ofSetColor(210, 210, 210, (int)gModuleDrawAlpha);
   DrawTextNormal(log, 5, 193);
   ofPopStyle();
}

void DynamicModule::Poll()
{
   CompileResult result;
   bool hasResult = false;
   {
      std::lock_guard<std::mutex> lock(mResultMutex);
      if (mPendingResult.ready)
      {
         result = std::move(mPendingResult);
         mPendingResult = CompileResult();
         hasResult = true;
      }
   }

   if (hasResult)
   {
      mLastLog = result.log;

      if (result.success)
      {
         ApplyCompiledLibrary(result.libraryPath);
      }
      else
      {
         mStatus = "compile failed, still using previous DSP";
         juce::File(result.libraryPath).deleteFile();
      }
   }

   if (!mCompiling && mCompileAgain.exchange(false))
      StartCompile();
}

void DynamicModule::StartCompile()
{
   if (mCompiling.exchange(true))
   {
      mCompileAgain = true;
      return;
   }

   juce::File sourceFile(mSourcePath);
   if (!sourceFile.existsAsFile())
   {
      mCompiling = false;
      mStatus = "source file not found";
      mLastLog = sourceFile.getFullPathName().toStdString();
      return;
   }

   if (mCompileThread.joinable())
      mCompileThread.join();

   const int buildId = ++sBuildCounter;
   juce::File outputFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("bespoke_dynamic_dsp_" + juce::String(buildId) + "_" + juce::String(juce::Time::currentTimeMillis()) + GetLibraryExtension());
   const juce::StringArray command = BuildCompilerCommand(sourceFile, outputFile);

   mStatus = "compiling " + sourceFile.getFileName().toStdString() + "...";

   mCompileThread = std::thread([this, command, outputFile]()
                                {
                                   juce::ChildProcess process;
                                   CompileResult result;
                                   result.libraryPath = outputFile.getFullPathName().toStdString();

                                   if (!process.start(command))
                                   {
                                      result.log = "failed to start compiler:\n" + command.joinIntoString(" ").toStdString();
                                   }
                                   else
                                   {
                                      result.log = process.readAllProcessOutput().toStdString();
                                      result.success = process.getExitCode() == 0 && outputFile.existsAsFile();
                                      if (!result.success)
                                      {
                                         if (result.log.empty())
                                            result.log = "compiler exited with code " + std::to_string(process.getExitCode());
                                         outputFile.deleteFile();
                                      }
                                   }

                                   {
                                      std::lock_guard<std::mutex> lock(mResultMutex);
                                      mPendingResult = std::move(result);
                                      mPendingResult.ready = true;
                                   }
                                   mCompiling = false;
                                });
}

void DynamicModule::ApplyCompiledLibrary(const std::string& path)
{
   const std::string oldPath = mLoadedLibraryPath;
   bool loaded = false;
   const juce::File libraryFile(path);
   const juce::File sourceFile(mSourcePath);
   std::string loadedName = sourceFile.getFileNameWithoutExtension().toStdString();
   std::string loadedDescription = "legacy module: no GetDSPMetadata()";
   if (loadedName.empty())
      loadedName = libraryFile.getFileNameWithoutExtension().toStdString();
   std::array<std::string, 8> loadedParamNames;
   for (int i = 0; i < 8; ++i)
      loadedParamNames[i] = "param " + std::to_string(i);

   {
      std::lock_guard<std::mutex> lock(mDspMutex);

      UnloadDsp();
      mLoadedLibraryPath.clear();

      auto library = std::make_unique<juce::DynamicLibrary>();
      if (!library->open(path))
      {
         mStatus = "compiled, but failed to load the shared library";
         mLastLog += "\nfailed to open: " + path;
      }
      else
      {
         auto create = reinterpret_cast<CustomDSPCreateFn>(library->getFunction("CreateDSP"));
         auto destroy = reinterpret_cast<CustomDSPDestroyFn>(library->getFunction("DestroyDSP"));

         if (create == nullptr || destroy == nullptr)
         {
            mStatus = "compiled, but CreateDSP/DestroyDSP are missing";
            mLastLog += "\nmissing extern \"C\" factory symbols in: " + path;
         }
         else
         {
            CustomDSP* dsp = nullptr;
            try
            {
               dsp = create();
               if (dsp != nullptr)
                  dsp->Init(gSampleRate > 0 ? (double)gSampleRate : 44100.0, gBufferSize > 0 ? gBufferSize : 512);
            }
            catch (...)
            {
               if (dsp != nullptr)
                  destroy(dsp);
               dsp = nullptr;
            }

            if (dsp != nullptr)
            {
               auto metadataFunction = reinterpret_cast<CustomDSPMetadataFn>(library->getFunction("GetDSPMetadata"));
               if (metadataFunction != nullptr)
               {
                  const DSPMetadata* metadata = metadataFunction();
                  if (metadata != nullptr)
                  {
                     if (metadata->name != nullptr && metadata->name[0] != '\0')
                     {
                        loadedName = CopyMetadataString(metadata->name, 96);
                        loadedDescription.clear();
                     }

                     if (metadata->description != nullptr)
                        loadedDescription = CopyMetadataString(metadata->description, 256);

                     for (int i = 0; i < 8; ++i)
                     {
                        if (metadata->paramNames[i] != nullptr && metadata->paramNames[i][0] != '\0')
                           loadedParamNames[i] = CopyMetadataString(metadata->paramNames[i], 64);
                     }
                  }
               }

               if (loadedName.empty())
                  loadedName = "custom dsp";
               if (loadedDescription.empty())
                  loadedDescription = "C++ DSP loaded from " + sourceFile.getFileName().toStdString();

               mDsp = dsp;
               mCreateDSP = create;
               mDestroyDSP = destroy;
               mDspLibrary = std::move(library);
               mLoadedLibraryPath = path;
               loaded = true;
               mStatus = "loaded " + sourceFile.getFileName().toStdString();
            }
            else
            {
               mStatus = "compiled, but the DSP instance failed to initialize";
            }
         }
      }
   }

   if (!loaded)
   {
      juce::File(path).deleteFile();
   }
   else
   {
      mDspName = loadedName;
      mDspDescription = loadedDescription;
      mParamNames = loadedParamNames;
      ApplyMetadataToControls();
   }

   if (!oldPath.empty() && oldPath != path)
      juce::File(oldPath).deleteFile();
}

void DynamicModule::RefreshPresetList()
{
   if (mPresetDropdown == nullptr)
      return;

   mPresetPaths.clear();
   mPresetDropdown->Clear();

   const auto presets = FindPresetSources();
   int index = 0;
   for (const auto& preset : presets)
   {
      mPresetPaths.push_back(preset.getFullPathName().toStdString());
      mPresetDropdown->AddLabel(preset.getFileNameWithoutExtension().toStdString(), index);
      ++index;
   }

   if (mPresetPaths.empty())
      mPresetIndex = -1;
}

void DynamicModule::SyncPresetSelection()
{
   mPresetIndex = -1;

   if (!mSourcePath.empty())
   {
      const juce::File source(mSourcePath);
      for (size_t i = 0; i < mPresetPaths.size(); ++i)
      {
         if (juce::File(mPresetPaths[i]) == source)
         {
            mPresetIndex = (int)i;
            break;
         }
      }
   }
}

void DynamicModule::ApplyMetadataToControls()
{
   for (int i = 0; i < 8; ++i)
   {
      if (mParamSliders[i] != nullptr)
         mParamSliders[i]->SetOverrideDisplayName(mParamNames[i]);
   }
}

void DynamicModule::UnloadDsp()
{
   if (mDsp != nullptr && mDestroyDSP != nullptr)
      mDestroyDSP(mDsp);

   mDsp = nullptr;
   mCreateDSP = nullptr;
   mDestroyDSP = nullptr;
   mDspLibrary.reset();
}

juce::StringArray DynamicModule::BuildCompilerCommand(const juce::File& sourceFile, const juce::File& outputFile) const
{
   juce::StringArray args;
   const juce::String compiler = GetCompilerPath();
   const juce::String standard = GetCxxStandard();

   juce::StringArray includeDirs;
   includeDirs.addIfNotAlreadyThere(GetSourceDirectory().getFullPathName());
   includeDirs.addIfNotAlreadyThere(sourceFile.getParentDirectory().getFullPathName());
   includeDirs.addIfNotAlreadyThere(GetBundledModuleDirectory().getFullPathName());

   args.add(compiler);

#if JUCE_MSVC
   args.add("/nologo");
   args.add("/LD");
   args.add("/O2");
   args.add("/std:c++" + standard);
   for (const auto& includeDir : includeDirs)
      args.add("/I" + includeDir);
   args.add("/DCUSTOM_DSP_PLUGIN_BUILD=1");
   args.add(sourceFile.getFullPathName());
   args.add("/Fe:" + outputFile.getFullPathName());

   juce::File objectDir = outputFile.getParentDirectory().getChildFile(outputFile.getFileNameWithoutExtension() + "_obj");
   objectDir.createDirectory();
   args.add("/Fo" + objectDir.getFullPathName() + "\\");
#else
#if JUCE_MAC
   args.add("-dynamiclib");
#else
   args.add("-shared");
   args.add("-fPIC");
#endif
   args.add("-O3");
   args.add("-std=c++" + standard);
   for (const auto& includeDir : includeDirs)
      args.add("-I" + includeDir);
   args.add("-DCUSTOM_DSP_PLUGIN_BUILD=1");
   args.add(sourceFile.getFullPathName());
   args.add("-o");
   args.add(outputFile.getFullPathName());
#endif

   return args;
}

void DynamicModule::ButtonClicked(ClickButton* button, double time)
{
   if (button == mBrowseButton)
   {
      juce::File initialFile(mSourcePath);
      juce::File initialDir = initialFile.existsAsFile() ? initialFile.getParentDirectory() : GetSourceDirectory();

      BrowseForFileToOpen("Select custom DSP source", initialDir, "*.cpp", [this](const juce::FileChooser& chooser)
                          {
                             const juce::File file = GetChosenFileForReading(chooser);
                             if (file.existsAsFile())
                             {
                                mSourcePath = file.getFullPathName().toStdString();
                                if (mSourcePathEntry != nullptr)
                                   mSourcePathEntry->SetText(mSourcePath);
                                mModuleSaveData.SetString("source", mSourcePath);
                                SyncPresetSelection();
                                mStatus = "source selected; press Compile & Reload";
                             }
                          });
   }
   else if (button == mCompileButton)
   {
      StartCompile();
   }
}

void DynamicModule::TextEntryComplete(TextEntry* entry)
{
   if (entry == mSourcePathEntry)
   {
      mSourcePath = entry->GetText();
      mModuleSaveData.SetString("source", mSourcePath);
      SyncPresetSelection();
      mStatus = "source selected; press Compile & Reload";
   }
}

void DynamicModule::DropdownUpdated(DropdownList* list, int oldVal, double time)
{
   if (list != mPresetDropdown)
      return;

   if (mPresetIndex < 0 || mPresetIndex >= (int)mPresetPaths.size())
      return;

   mSourcePath = mPresetPaths[mPresetIndex];
   if (mSourcePathEntry != nullptr)
      mSourcePathEntry->SetText(mSourcePath);
   mModuleSaveData.SetString("source", mSourcePath);
   mStatus = "selected " + juce::File(mSourcePath).getFileName().toStdString() + "; compiling...";
   StartCompile();
}

void DynamicModule::LoadLayout(const ofxJSONElement& moduleInfo)
{
   mModuleSaveData.LoadString("target", moduleInfo);
   mSourcePath = mModuleSaveData.LoadString("source", moduleInfo, mSourcePath);

   SyncPresetSelection();
   SetUpFromSaveData();
}

void DynamicModule::SetUpFromSaveData()
{
   SetTarget(TheSynth->FindModule(mModuleSaveData.GetString("target")));

   if (mSourcePathEntry != nullptr)
      mSourcePathEntry->SetText(mSourcePath);

   if (!mSourcePath.empty() && juce::File(mSourcePath).existsAsFile())
      StartCompile();
}
