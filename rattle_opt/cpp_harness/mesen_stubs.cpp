// SPDX-License-Identifier: GPL-3.0-only
// Minimal standalone host stubs for linking real Core/GBA/GbaDefaultVideoFilter.cpp
// and Core/Shared/Video/BaseVideoFilter.cpp without SDL/UI/Debugger.
#include "pch.h"
#include "mesen_stubs.h"
#include "Shared/Emulator.h"
#include "Shared/EmuSettings.h"
#include "Shared/RewindManager.h"
#include "Shared/MessageManager.h"
#include "Shared/Video/BaseVideoFilter.h"
#include "Shared/Video/RotateFilter.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/PNGHelper.h"

// Unused forward-declared classes owned by Emulator's unique_ptr/shared_ptr (always null in stub)
class DebugHud {};
class NotificationManager {};
class BatteryManager {};
class SoundMixer {};
class VideoRenderer {};
class VideoDecoder {};
class SaveStateManager {};
class CheatManager {};
class MovieManager {};
class HistoryViewer {};
class AudioPlayerHud {};
class DebugStats {};
class FrameLimiter {};
class ShortcutKeyHandler {};
class SystemActionManager {};
class IDebugger {};
class ExpressionEvaluator {};
class MemoryDumper {};
class MemoryAccessCounter {};
class CodeDataLogger {};
class Disassembler {};
class DisassemblySearch {};
class LabelManager {};
class CdlManager {};
class TraceLogFileSaver {};

StubHostState& GetStubHostState() {
	static StubHostState s;
	return s;
}

Emulator::Emulator() :
	_settings(new EmuSettings(this)),
	_rewindManager(new RewindManager(this))
{
}
Emulator::~Emulator() {}
bool Emulator::IsPaused() { return GetStubHostState().paused; }
void Emulator::GetScreenRotationOverride(uint32_t&) {}

Emulator* CreateStubEmulator() { return new Emulator(); }
void DestroyStubEmulator(Emulator* emu) { delete emu; }

EmuSettings::EmuSettings(Emulator*) {}
VideoConfig& EmuSettings::GetVideoConfig() { return GetStubHostState().videoCfg; }
GbaConfig& EmuSettings::GetGbaConfig() { return GetStubHostState().gbaCfg; }
OverscanDimensions EmuSettings::GetOverscan() { return GetStubHostState().overscan; }
void EmuSettings::Serialize(Serializer&) {}

RewindManager::RewindManager(Emulator*) {}
RewindManager::~RewindManager() {}
bool RewindManager::IsRewinding() { return GetStubHostState().rewinding; }
void RewindManager::ProcessNotification(ConsoleNotificationType, void*) {}
void RewindManager::RecordInput(vector<shared_ptr<BaseControlDevice>>) {}
bool RewindManager::SetInput(BaseControlDevice*) { return false; }

VirtualFile::VirtualFile() {}
Debugger::~Debugger() {}

RotateFilter::RotateFilter(uint32_t angle) : _angle(angle) {}
RotateFilter::~RotateFilter() {}
uint32_t* RotateFilter::ApplyFilter(uint32_t* in, uint32_t, uint32_t) { return in; }
FrameInfo RotateFilter::GetFrameInfo(FrameInfo info) { return info; }

string FolderUtilities::GetScreenshotFolder() { return ""; }
string FolderUtilities::GetFilename(string filepath, bool) { return filepath; }
string FolderUtilities::CombinePath(string folder, string filename) { return folder + filename; }

bool PNGHelper::WritePNG(string, uint32_t*, uint32_t, uint32_t, uint32_t) { return false; }
bool PNGHelper::WritePNG(std::stringstream&, uint32_t*, uint32_t, uint32_t, uint32_t) { return false; }

void MessageManager::DisplayMessage(string, string, string, string) {}
