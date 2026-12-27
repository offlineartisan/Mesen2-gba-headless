// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "Shared/SettingTypes.h"

class Emulator;

struct StubHostState {
	VideoConfig videoCfg = {};
	GbaConfig gbaCfg = {};
	OverscanDimensions overscan = {};
	bool rewinding = false;
	bool paused = false;
};

StubHostState& GetStubHostState();
Emulator* CreateStubEmulator();
void DestroyStubEmulator(Emulator* emu);
