HUNTERLINK 0.5.9-dev is distributed under the GNU GPL version 3.0. See `LICENSE`.

The visual shell primitives and seven-theme palette are adapted from `qiuye1314/apple-visionpro-interaction`, commit `cec89f56c3384aee604e02f772a4ea60be018356`. The adapted files are `third_party/apple-visionpro-interaction/SpatialChrome.h` and `SpatialTheme.h`. The upstream repository is licensed under GPL-3.0. Its complete license is included in `third_party/apple-visionpro-interaction/LICENSE-GPL-3.0.txt`, and this release includes the corresponding HUNTERLINK source archive.

The binary statically includes Dear ImGui 1.91.9b, Copyright (c) 2014-2025 Omar Cornut, distributed under the MIT License. The complete license is included in `LICENSE-IMGUI.txt`.

The binary statically includes MinHook 1.3.4, Copyright (C) Tsuda Kageyu, distributed under the BSD 2-Clause License. The complete license is included in `LICENSE-MINHOOK.txt`.

The plugin links against Windows system libraries for User32, GDI, DWM, DXGI, Direct3D 11, Windows Imaging Component and COM. These libraries are provided by Microsoft Windows and are not bundled here.


The gathering classifier, build offsets and native request checks in src/native_modules.c are adapted in C from the MIT-licensed PickupAll project by LoneWolfYamamoto. The original copyright and complete MIT permission notice are included in third_party/PickupAll-LICENSE.txt and the release file LICENSE-PICKUPALL.txt. The source repository is https://github.com/LoneWolfYamamoto/PickupAll. The referenced source snapshot is recorded in docs/gathering-policy-v4.md. The C implementation also includes an original manual-action observer and limits automatic pickup to the game's currently selected prompt and native proximity flag. HunterLink runs through Stracker's Loader and has no SharpPluginLoader runtime dependency.

PouchResetKey by LoneWolfYamamoto remains a behavioral and game-layout reference for the inventory module. Its source repository is https://github.com/LoneWolfYamamoto/PouchResetKey. HunterLink does not bundle that project's DLL.

The E-key animation-speed feature uses the documented `Model.AnimationLayer` and `AnimationLayerComponent.Speed` member offsets from the locally inspected SharpPluginLoader.Core API as a layout reference. No SharpPluginLoader source code or binary is included, and HunterLink has no SharpPluginLoader runtime dependency.
