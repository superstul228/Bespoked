[![Build Status](https://dev.azure.com/awwbees/BespokeSynth/_apis/build/status/BespokeSynth.BespokeSynth?branchName=main)](https://dev.azure.com/awwbees/BespokeSynth/_build/latest?definitionId=1&branchName=main)
[![Contributor Covenant](https://img.shields.io/badge/Contributor%20Covenant-2.1-4baaaa.svg)](code_of_conduct.md)
[![Fork release](https://img.shields.io/github/v/release/superstul228/Bespoked?label=fork%20release)](https://github.com/superstul228/Bespoked/releases)


# BespokeSynth Fork: C++ DSP Modules On The Fly

> Этот репозиторий — публичный форк [BespokeSynth](https://github.com/BespokeSynth/BespokeSynth)
> от [@superstul228](https://github.com/superstul228). Вся базовая функциональность оригинального
> проекта сохранена. Главное отличие форка — **DynamicModule**: можно писать DSP-модули на C++,
> подключать их как `.cpp` и пересобирать на лету, не перезапуская BespokeSynth.

> This is a public fork of [BespokeSynth](https://github.com/BespokeSynth/BespokeSynth) by
> [@superstul228](https://github.com/superstul228). The upstream feature set is preserved. The main
> difference is **DynamicModule**: write C++ DSP modules as `.cpp` files and hot-reload them without
> restarting BespokeSynth.

## Что добавлено в форке / Fork features

- **`DynamicModule` (`dynamicmodule`)** — аудиомодуль-контейнер, который асинхронно компилирует
  пользовательский `.cpp` во временную разделяемую библиотеку и подменяет работающий DSP без остановки
  аудиопотока.
- **`CustomModuleAPI.h`** — стабильный C++-контракт с `CustomDSP`, `Init()` и `Process()`, а также
  `extern "C"`-фабриками `CreateDSP()` / `DestroyDSP()`.
- **Метаданные модулей** — необязательный `GetDSPMetadata()` задаёт имя, описание и восемь русских
  подписей параметров; хост копирует строки до выгрузки библиотеки.
- **Быстрый выбор пресета** — dropdown сканирует `Source/custom_dsp/` и установленный
  `dynamic_modules/custom_dsp/`, подставляет `.cpp` и сразу запускает компиляцию.
- **Hot-reload без простоя** — компиляция выполняется в фоновом потоке через `juce::ChildProcess`;
  подмена DSP защищена мьютексом с `try_to_lock`, поэтому аудиопоток никогда не ждёт компилятор.
- **Безопасная ошибка сборки** — stdout/stderr компилятора отображаются в модуле, а при ошибке
  продолжает работать предыдущая загруженная версия DSP.
- **8 параметров и UI** — восемь слайдеров (`params[0..7]`), имя/описание модуля, выбор `.cpp`,
  dropdown пресетов, кнопка `Compile & Reload`, поле пути к исходнику и статус загрузки.
- **7 готовых DSP-модулей** — `bytebeat_synth`, `hex_glitch`, `cellular_drone`, `spectral_freeze`,
  `turing_arp`, `chaos_lfo`, `tracker_synth`.
- **Пример** — `Source/test_custom_dsp.cpp`, tanh-сатуратор с параметрами `drive` и `mix`.
- **Release CI** — GitHub Actions собирает Linux/Windows-архивы по тегу `v*` или вручную и прикрепляет
  их к GitHub Release.

- **`DynamicModule` (`dynamicmodule`)** — an audio module that compiles a user `.cpp` into a temporary
  shared library on a worker thread and swaps the running DSP without stopping the audio stream.
- **`CustomModuleAPI.h`** — a small C++ contract built around `CustomDSP`, `Init()` and `Process()`,
  with `extern "C"` factories `CreateDSP()` / `DestroyDSP()`.
- **Module metadata** — optional `GetDSPMetadata()` supplies a name, a description and eight parameter
  labels; the host copies the strings before unloading the library.
- **Fast preset switching** — a dropdown scans `Source/custom_dsp/` and the installed
  `dynamic_modules/custom_dsp/`, selects the `.cpp` and starts compilation immediately.
- **Non-blocking hot reload** — compilation runs through `juce::ChildProcess`; the DSP swap is guarded
  by a `try_to_lock` mutex, so the audio thread never waits for the compiler.
- **Safe failed builds** — compiler stdout/stderr is shown in the module and the previously loaded DSP
  keeps running when compilation fails.
- **Eight parameters and UI** — eight sliders mapped to `params[0..7]`, module name/description, a
  `.cpp` picker, a preset dropdown, `Compile & Reload`, a source-path field and load status.
- **Seven ready-to-use DSP modules** — `bytebeat_synth`, `hex_glitch`, `cellular_drone`,
  `spectral_freeze`, `turing_arp`, `chaos_lfo`, `tracker_synth`.
- **Example** — `Source/test_custom_dsp.cpp`, a tanh saturator driven by the `drive` and `mix` params.
- **Release CI** — GitHub Actions builds Linux/Windows archives for `v*` tags or manual runs and
  attaches them to a GitHub Release.

## Быстрый старт: свой C++ DSP / Quick start: custom C++ DSP

1. Соберите проект или скачайте архив из раздела [Releases](https://github.com/superstul228/Bespoked/releases).
   В релизном архиве `CustomModuleAPI.h`, пример и 7 пресетов лежат в `dynamic_modules/`.
2. В Bespoke откройте quick spawn (двойной Shift или правый клик по пустому месту), найдите
   `dynamicmodule` и создайте модуль. Выберите готовый модуль в dropdown `preset` — он скомпилируется
   автоматически. Для своего файла используйте поле `source` и `browse`.
3. Напишите свой `.cpp` рядом с `CustomModuleAPI.h`:

```cpp
#include "CustomModuleAPI.h"

class MyDSP final : public CustomDSP
{
public:
   void Init(double sampleRate, int bufferSize) override {}

   void Process(float** inputs, float** outputs, int numChannels, int numSamples, float* params) override
   {
      for (int ch = 0; ch < numChannels; ++ch)
         for (int i = 0; i < numSamples; ++i)
            outputs[ch][i] = inputs[ch][i] * params[0];
   }
};

extern "C" CUSTOM_DSP_API CustomDSP* CreateDSP() { return new MyDSP(); }
extern "C" CUSTOM_DSP_API void DestroyDSP(CustomDSP* dsp) { delete dsp; }
```

4. Укажите путь к `.cpp` в поле `source` (или нажмите `browse`) и нажмите `Compile & Reload`.
   Ошибки компилятора появятся прямо в модуле.
5. `params[0..7]` соответствуют восьми слайдерам. `outputs` может совпадать с `inputs` (in-place),
   поэтому не перезаписывайте сэмпл до его чтения. `Init()` вызывается при каждой успешной загрузке.

Необязательные метаданные добавляют имя, описание и подписи параметров:

```cpp
extern "C" CUSTOM_DSP_API const DSPMetadata* GetDSPMetadata()
{
   static const DSPMetadata metadata{
      "My DSP", "short description", { "gain", "tone", "mix", "param 3", "param 4", "param 5", "param 6", "param 7" }
   };
   return &metadata;
}
```

Компилятор по умолчанию: `c++` на Linux/macOS и `cl.exe` на Windows (запускайте из Developer Command
Prompt). Другой компилятор можно задать переменной окружения
`BESPOKE_DYNAMIC_MODULE_COMPILER=/path/to/compiler`.

1. Build the project or download a release archive. In release archives, `CustomModuleAPI.h`, the
   example and the seven presets live in `dynamic_modules/`.
2. Open quick spawn in Bespoke (double-tap Shift or right-click empty canvas), search for
   `dynamicmodule` and spawn it. Pick a ready module from the `preset` dropdown to compile it
   automatically, or choose your own file with `source` / `browse`.
3. Put your `.cpp` next to `CustomModuleAPI.h` and implement the contract shown above.
4. Set the `source` path (or use `browse`) and press `Compile & Reload`. Compiler errors are shown
   inside the module.
5. `params[0..7]` are wired to the eight sliders. `outputs` may alias `inputs` (in-place), so read a
   sample before overwriting it. `Init()` runs after every successful reload.

Optional metadata supplies the module name, description and parameter labels through
`GetDSPMetadata()`; see the Russian section above for the exact struct.

Default compiler: `c++` on Linux/macOS and `cl.exe` on Windows (run Bespoke from a Developer Command
Prompt). Override it with `BESPOKE_DYNAMIC_MODULE_COMPILER=/path/to/compiler`.

## Встроенные DSP-пресеты / Built-in DSP presets

- `bytebeat_synth.cpp` — bytebeat-синтез с морфингом формул и квантованием.
- `hex_glitch.cpp` — повтор/реверс буфера, биткраш и sample-rate reduction.
- `cellular_drone.cpp` — клеточный автомат на четырёх дроновых голосах.
- `spectral_freeze.cpp` — STFT phase-vocoder заморозка спектра, питч и федбек.
- `turing_arp.cpp` — Turing-регистр, пентатоника, синтез и синхронное эхо.
- `chaos_lfo.cpp` — логистический хаос для фильтра, тремоло, панорамы и тона.
- `tracker_synth.cpp` — 4-канальный трекер: pulse, triangle, FM, LFSR-шум, 0xy/1xx/2xx/Exx/Cxx.

- `bytebeat_synth.cpp` — bytebeat synthesis with formula morphing and bit reduction.
- `hex_glitch.cpp` — buffer repeat/reverse, bitcrush and sample-rate reduction.
- `cellular_drone.cpp` — cellular automaton driving four drone voices.
- `spectral_freeze.cpp` — STFT phase-vocoder spectral freeze with pitch and feedback.
- `turing_arp.cpp` — Turing register, pentatonic scale, synth voice and synced echo.
- `chaos_lfo.cpp` — logistic chaos for filter, tremolo, pan and tone.
- `tracker_synth.cpp` — 4-channel tracker: pulse, triangle, FM, LFSR noise, 0xy/1xx/2xx/Exx/Cxx.

## Arch Linux / CachyOS

Локальный PKGBUILD лежит в `packaging/`. Он собирает текущее дерево и ставит
`/usr/bin/BespokeSynth`; пакет `bespokesynth-mod` конфликтует с Arch-пакетом `bespokesynth`.

```shell
cd packaging
makepkg -si
```

The local PKGBUILD is in `packaging/`. It builds the current source tree and installs
`/usr/bin/BespokeSynth`; the `bespokesynth-mod` package conflicts with the Arch `bespokesynth` package.

## Releases / Релизы

Тег вида `v1.3.0-bespoked` запускает `.github/workflows/release-fork.yml`, который собирает релизные
архивы `Bespoked-Linux-x86_64.tar.gz` и `Bespoked-Windows-x86_64.zip` и прикрепляет их к GitHub
Release. Ручной запуск (`workflow_dispatch`) принимает имя тега. В каждом архиве лежат бинарник,
`resource/`, `dynamic_modules/CustomModuleAPI.h` и семь DSP-модулей
`dynamic_modules/custom_dsp/*.cpp`.

A `v1.3.0-bespoked`-style tag triggers `.github/workflows/release-fork.yml`, which builds
`Bespoked-Linux-x86_64.tar.gz` and `Bespoked-Windows-x86_64.zip` and attaches them to the GitHub
Release. Manual runs (`workflow_dispatch`) take a tag name. Each archive contains the binary,
`resource/`, `dynamic_modules/CustomModuleAPI.h` and the seven DSP modules under
`dynamic_modules/custom_dsp/*.cpp`.

---

# Bespoke Synth

A software modular synth that I've been building for myself since 2011, and now you can use it!

[Nightly Build](https://github.com/BespokeSynth/BespokeSynth/releases/tag/Nightly) (updated every commit)

You can find the most recent builds for Mac/Windows/Linux at http://bespokesynth.com, or in the [Releases](https://github.com/BespokeSynth/BespokeSynth/releases) section on GitHub.

Join the [Bespoke Discord](https://discord.gg/YdTMkvvpZZ) for support and to discuss with the community.


## Documentation

* [Official documentation](https://www.bespokesynth.com/docs/)
* [Searchable, community-written documentation](https://github.com/BespokeSynth/BespokeSynthDocs/wiki)


## Screenshot

![screenshot](screenshot-1.png)


## Basic Overview/Tutorial Video

[![Bespoke Overview](https://img.youtube.com/vi/SYBc8X2IxqM/0.jpg)](https://www.youtube.com/watch?v=SYBc8X2IxqM)
* https://youtu.be/SYBc8X2IxqM

### Quick Reference

![quick reference](bespoke_quick_reference.png)


### Features

* live-patchable environment, so you can build while the music is playing
* VST, VST3, LV2 hosting
* Python livecoding
* MIDI & OSC controller mapping
* Works on Windows, Mac, and Linux


### License

[GNU GPL v3](LICENSE)


### Releases

Sign up here to receive an email whenever I put out a new release: http://bespokesynth.substack.com/


### Contributing

[See our contributing guidelines](CONTRIBUTING.md)


### Building

Building Bespoke from source is easy and fun! The basic cmake prescription gives you a completed
executable which is ready to run on your system in many cases. If your system does not have `cmake` installed already you must do so.

```shell
git clone https://github.com/BespokeSynth/BespokeSynth   # replace this with your fork if you forked
cd BespokeSynth
git submodule update --init --recursive
cmake -Bignore/build -DCMAKE_BUILD_TYPE=Release
cmake --build ignore/build --parallel 4 --config Release
```

This will produce a release build in `ignore/build/Source/BespokeSynth_artefacts`.

There are a few useful options to the *first* cmake command which many folks choose to use.

* `-DBESPOKE_VST2_SDK_LOCATION=/path/to/sdk` will activate VST2 hosting support in your built
  copy of Bespoke if you have access to the VST SDK
* `-DBESPOKE_ASIO_SDK_LOCATION=/path/to/sdk` (windows only) will activate ASIO support on windows in your built copy of Bespoke if you have access to the ASIO SDK
* `-DBESPOKE_SPACEMOUSE_SDK_LOCATION=/path/to/sdk` (windows only) will activate SpaceMouse canvas navigation support on windows in your built copy of Bespoke if you have access to the SpaceMouse SDK
* `-DBESPOKE_PYTHON_ROOT=/...` will override the automatically detected python root. In some cases with M1 mac builds in homebrew this is useful.
* `-DCMAKE_BUILD_TYPE=Debug` will produce a build with debug information available
* `-A x64` (windows only) will force visual studio to build for 64 bit architectures, in the event this is not your default
* `-GXcode` (mac only) will eject xcode project files rather than the default make files
* `-DCMAKE_INSTALL_PREFIX=/usr` (only used on Linux) will set the `CMAKE_INSTALL_PREFIX` which guides both where your
  built bespoke looks for resources and also where it installs. After a build on Linux with this configured, you can
  do `sudo cmake --install ignore/build` and bespoke will install correctly into this directory. The cmake default is `/usr/local`.

The directory name `ignore/build` is arbitrary. Bespoke is set up to `.gitignore` everything in the `ignore` directory but you
can use any directory name you want for a build or have multiple builds also.

For building on Linux, you can also use [`just`](https://github.com/casey/just) to build by running `just build`. Use `just list` to see other options available with `just`.

To be able to build you will need a few things, depending on your OS

* All systems require an install of git
* On Windows:
    * Install Visual Studio 2019 Community Edition. When you install Visual Studio, make sure to include CLI tools and CMake, which are included in
      'Optional CLI support' and 'Toolset for Desktop' install bundles
    * Python from python.org
    * Run all commands from the visual studio command shell which will be available after you install VS.
* On MacOS: install xcode; install xcode command line tools with `xcode-select --install` and install cmake with `brew install cmake` if you use homebrew or from cmake.org if not
* On Linux you probably already have everything (gcc, git, etc...), but you will need to install required packages. The full list we
  install on a fresh ubuntu 20 box are listed in the azure-pipelines.yml
    * Some distributions may have slightly different package names like for instance Debian bookworm: You need to replace `alsa` and `alsa-tools` with `alsa-utils`

#### Building for iOS

Bespoke also runs on iPhone and iPad. You can open, play, edit and save patches. Python script modules
and plugin hosting aren't available on iOS.

You'll need a Mac with Xcode, an Apple account signed in to Xcode (Xcode > Settings > Accounts) and a device running
iOS 13 or later. A free account works, but apps it installs stop launching after 7 days until you reinstall them.
On iOS 16 and later, turn on Developer Mode on the device (Settings > Privacy & Security > Developer Mode).

Find your team id in Xcode > Settings > Accounts, or under Membership in the Apple developer portal, then:

```shell
cmake -Bignore/build-ios -GXcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM=<your team id>
open ignore/build-ios/BespokeSynth.xcodeproj
```

In Xcode, pick the BespokeSynth scheme and your connected device, then run. Or build from the command line, and
install with `xcrun devicectl device install app --device <device> <path to BespokeSynth.app>`:

```shell
xcodebuild -project ignore/build-ios/BespokeSynth.xcodeproj -scheme BespokeSynth -configuration Release \
    -destination "platform=iOS,id=<device id>" -allowProvisioningUpdates build
```

iOS-specific options for the first cmake command:

* `-DBESPOKE_IOS_BUNDLE_ID=com.yourname.bespokesynth` sets the app's bundle id. It defaults to one derived from your
  team id, since a bundle id can only be registered to one team.
* `-DBESPOKE_IOS_LINK_MULTICAST=ON` requests the multicast networking entitlement, which Ableton Link needs to find
  peers on the network. Apple has to grant it to your team first, and then it has to be enabled on your App ID, or
  signing fails. Without it, the `abletonlink` module never sees any peers. If you don't need `abletonlink`, you can
  ignore this.
* `-DBESPOKE_IOS_BUILD_NUMBER=...` sets the build number. It defaults to the time cmake was configured.

#### Building for Android

Android support is at an early stage. You can open, play, edit and save patches, and files are opened and saved
through the system file picker. Python script modules and plugin hosting aren't available on Android.

You'll need JDK 17 and the Android SDK (with NDK 27.2.12479018 and CMake 3.31.6; Android Studio installs these, or
use the command line tools' `sdkmanager`), and a 64-bit ARM device running Android 7 or later with USB debugging on.
Gradle drives the top-level CMakeLists.txt, so there's no separate cmake step:

```shell
cd scripts/android
ANDROID_HOME=<path to sdk> ./gradlew assembleRelease
adb install -r ../../build/android/app/outputs/apk/release/app-release.apk
```

You can also open `scripts/android` in Android Studio. A local release build is signed with your debug key; the
nightly APKs are signed with the project's release key, so switching between the two needs an uninstall first. Bespoke's user data folder is `Android/data/com.ryanchallinor.bespokesynth/files/BespokeSynth`
on the device's shared storage, and its log goes to logcat (`adb logcat -s bespoke`).
