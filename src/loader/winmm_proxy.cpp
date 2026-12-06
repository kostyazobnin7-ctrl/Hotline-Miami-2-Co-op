#include "core/mod_main.hpp"
#include <windows.h>
#include <atomic>
#include <string>

namespace {
HMODULE g_real_winmm = nullptr;
std::atomic<bool> g_mod_started{false};

DWORD WINAPI mod_init_thread(LPVOID) {
    hm2coop::core::initialize_mod();
    return 0;
}

void trigger_mod_init_once() {
    bool expected = false;
    if (g_mod_started.compare_exchange_strong(expected, true)) {
        HANDLE h = CreateThread(nullptr, 0, mod_init_thread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
}
} // namespace

extern "C" {
FARPROC p_CloseDriver = nullptr;
FARPROC p_DefDriverProc = nullptr;
FARPROC p_DriverCallback = nullptr;
FARPROC p_DrvGetModuleHandle = nullptr;
FARPROC p_GetDriverModuleHandle = nullptr;
FARPROC p_NotifyCallbackData = nullptr;
FARPROC p_OpenDriver = nullptr;
FARPROC p_PlaySound = nullptr;
FARPROC p_PlaySoundA = nullptr;
FARPROC p_PlaySoundW = nullptr;
FARPROC p_SendDriverMessage = nullptr;
FARPROC p_WOW32DriverCallback = nullptr;
FARPROC p_WOW32ResolveMultiMediaHandle = nullptr;
FARPROC p_WOWAppExit = nullptr;
FARPROC p_aux32Message = nullptr;
FARPROC p_auxGetDevCapsA = nullptr;
FARPROC p_auxGetDevCapsW = nullptr;
FARPROC p_auxGetNumDevs = nullptr;
FARPROC p_auxGetVolume = nullptr;
FARPROC p_auxOutMessage = nullptr;
FARPROC p_auxSetVolume = nullptr;
FARPROC p_joy32Message = nullptr;
FARPROC p_joyConfigChanged = nullptr;
FARPROC p_joyGetDevCapsA = nullptr;
FARPROC p_joyGetDevCapsW = nullptr;
FARPROC p_joyGetNumDevs = nullptr;
FARPROC p_joyGetPos = nullptr;
FARPROC p_joyGetPosEx = nullptr;
FARPROC p_joyGetThreshold = nullptr;
FARPROC p_joyReleaseCapture = nullptr;
FARPROC p_joySetCapture = nullptr;
FARPROC p_joySetThreshold = nullptr;
FARPROC p_mci32Message = nullptr;
FARPROC p_mciDriverNotify = nullptr;
FARPROC p_mciDriverYield = nullptr;
FARPROC p_mciExecute = nullptr;
FARPROC p_mciFreeCommandResource = nullptr;
FARPROC p_mciGetCreatorTask = nullptr;
FARPROC p_mciGetDeviceIDA = nullptr;
FARPROC p_mciGetDeviceIDFromElementIDA = nullptr;
FARPROC p_mciGetDeviceIDFromElementIDW = nullptr;
FARPROC p_mciGetDeviceIDW = nullptr;
FARPROC p_mciGetDriverData = nullptr;
FARPROC p_mciGetErrorStringA = nullptr;
FARPROC p_mciGetErrorStringW = nullptr;
FARPROC p_mciGetYieldProc = nullptr;
FARPROC p_mciLoadCommandResource = nullptr;
FARPROC p_mciSendCommandA = nullptr;
FARPROC p_mciSendCommandW = nullptr;
FARPROC p_mciSendStringA = nullptr;
FARPROC p_mciSendStringW = nullptr;
FARPROC p_mciSetDriverData = nullptr;
FARPROC p_mciSetYieldProc = nullptr;
FARPROC p_mid32Message = nullptr;
FARPROC p_midiConnect = nullptr;
FARPROC p_midiDisconnect = nullptr;
FARPROC p_midiInAddBuffer = nullptr;
FARPROC p_midiInClose = nullptr;
FARPROC p_midiInGetDevCapsA = nullptr;
FARPROC p_midiInGetDevCapsW = nullptr;
FARPROC p_midiInGetErrorTextA = nullptr;
FARPROC p_midiInGetErrorTextW = nullptr;
FARPROC p_midiInGetID = nullptr;
FARPROC p_midiInGetNumDevs = nullptr;
FARPROC p_midiInMessage = nullptr;
FARPROC p_midiInOpen = nullptr;
FARPROC p_midiInPrepareHeader = nullptr;
FARPROC p_midiInReset = nullptr;
FARPROC p_midiInStart = nullptr;
FARPROC p_midiInStop = nullptr;
FARPROC p_midiInUnprepareHeader = nullptr;
FARPROC p_midiOutCacheDrumPatches = nullptr;
FARPROC p_midiOutCachePatches = nullptr;
FARPROC p_midiOutClose = nullptr;
FARPROC p_midiOutGetDevCapsA = nullptr;
FARPROC p_midiOutGetDevCapsW = nullptr;
FARPROC p_midiOutGetErrorTextA = nullptr;
FARPROC p_midiOutGetErrorTextW = nullptr;
FARPROC p_midiOutGetID = nullptr;
FARPROC p_midiOutGetNumDevs = nullptr;
FARPROC p_midiOutGetVolume = nullptr;
FARPROC p_midiOutLongMsg = nullptr;
FARPROC p_midiOutMessage = nullptr;
FARPROC p_midiOutOpen = nullptr;
FARPROC p_midiOutPrepareHeader = nullptr;
FARPROC p_midiOutReset = nullptr;
FARPROC p_midiOutSetVolume = nullptr;
FARPROC p_midiOutShortMsg = nullptr;
FARPROC p_midiOutUnprepareHeader = nullptr;
FARPROC p_midiStreamClose = nullptr;
FARPROC p_midiStreamOpen = nullptr;
FARPROC p_midiStreamOut = nullptr;
FARPROC p_midiStreamPause = nullptr;
FARPROC p_midiStreamPosition = nullptr;
FARPROC p_midiStreamProperty = nullptr;
FARPROC p_midiStreamRestart = nullptr;
FARPROC p_midiStreamStop = nullptr;
FARPROC p_mixerClose = nullptr;
FARPROC p_mixerGetControlDetailsA = nullptr;
FARPROC p_mixerGetControlDetailsW = nullptr;
FARPROC p_mixerGetDevCapsA = nullptr;
FARPROC p_mixerGetDevCapsW = nullptr;
FARPROC p_mixerGetID = nullptr;
FARPROC p_mixerGetLineControlsA = nullptr;
FARPROC p_mixerGetLineControlsW = nullptr;
FARPROC p_mixerGetLineInfoA = nullptr;
FARPROC p_mixerGetLineInfoW = nullptr;
FARPROC p_mixerGetNumDevs = nullptr;
FARPROC p_mixerMessage = nullptr;
FARPROC p_mixerOpen = nullptr;
FARPROC p_mixerSetControlDetails = nullptr;
FARPROC p_mmDrvInstall = nullptr;
FARPROC p_mmGetCurrentTask = nullptr;
FARPROC p_mmTaskBlock = nullptr;
FARPROC p_mmTaskCreate = nullptr;
FARPROC p_mmTaskSignal = nullptr;
FARPROC p_mmTaskYield = nullptr;
FARPROC p_mmioAdvance = nullptr;
FARPROC p_mmioAscend = nullptr;
FARPROC p_mmioClose = nullptr;
FARPROC p_mmioCreateChunk = nullptr;
FARPROC p_mmioDescend = nullptr;
FARPROC p_mmioFlush = nullptr;
FARPROC p_mmioGetInfo = nullptr;
FARPROC p_mmioInstallIOProcA = nullptr;
FARPROC p_mmioInstallIOProcW = nullptr;
FARPROC p_mmioOpenA = nullptr;
FARPROC p_mmioOpenW = nullptr;
FARPROC p_mmioRead = nullptr;
FARPROC p_mmioRenameA = nullptr;
FARPROC p_mmioRenameW = nullptr;
FARPROC p_mmioSeek = nullptr;
FARPROC p_mmioSendMessage = nullptr;
FARPROC p_mmioSetBuffer = nullptr;
FARPROC p_mmioSetInfo = nullptr;
FARPROC p_mmioStringToFOURCCA = nullptr;
FARPROC p_mmioStringToFOURCCW = nullptr;
FARPROC p_mmioWrite = nullptr;
FARPROC p_mmsystemGetVersion = nullptr;
FARPROC p_mod32Message = nullptr;
FARPROC p_mxd32Message = nullptr;
FARPROC p_sndPlaySoundA = nullptr;
FARPROC p_sndPlaySoundW = nullptr;
FARPROC p_tid32Message = nullptr;
FARPROC p_timeBeginPeriod = nullptr;
FARPROC p_timeEndPeriod = nullptr;
FARPROC p_timeGetDevCaps = nullptr;
FARPROC p_timeGetSystemTime = nullptr;
FARPROC p_timeGetTime = nullptr;
FARPROC p_timeKillEvent = nullptr;
FARPROC p_timeSetEvent = nullptr;
FARPROC p_waveInAddBuffer = nullptr;
FARPROC p_waveInClose = nullptr;
FARPROC p_waveInGetDevCapsA = nullptr;
FARPROC p_waveInGetDevCapsW = nullptr;
FARPROC p_waveInGetErrorTextA = nullptr;
FARPROC p_waveInGetErrorTextW = nullptr;
FARPROC p_waveInGetID = nullptr;
FARPROC p_waveInGetNumDevs = nullptr;
FARPROC p_waveInGetPosition = nullptr;
FARPROC p_waveInMessage = nullptr;
FARPROC p_waveInOpen = nullptr;
FARPROC p_waveInPrepareHeader = nullptr;
FARPROC p_waveInReset = nullptr;
FARPROC p_waveInStart = nullptr;
FARPROC p_waveInStop = nullptr;
FARPROC p_waveInUnprepareHeader = nullptr;
FARPROC p_waveOutBreakLoop = nullptr;
FARPROC p_waveOutClose = nullptr;
FARPROC p_waveOutGetDevCapsA = nullptr;
FARPROC p_waveOutGetDevCapsW = nullptr;
FARPROC p_waveOutGetErrorTextA = nullptr;
FARPROC p_waveOutGetErrorTextW = nullptr;
FARPROC p_waveOutGetID = nullptr;
FARPROC p_waveOutGetNumDevs = nullptr;
FARPROC p_waveOutGetPitch = nullptr;
FARPROC p_waveOutGetPlaybackRate = nullptr;
FARPROC p_waveOutGetPosition = nullptr;
FARPROC p_waveOutGetVolume = nullptr;
FARPROC p_waveOutMessage = nullptr;
FARPROC p_waveOutOpen = nullptr;
FARPROC p_waveOutPause = nullptr;
FARPROC p_waveOutPrepareHeader = nullptr;
FARPROC p_waveOutReset = nullptr;
FARPROC p_waveOutRestart = nullptr;
FARPROC p_waveOutSetPitch = nullptr;
FARPROC p_waveOutSetPlaybackRate = nullptr;
FARPROC p_waveOutSetVolume = nullptr;
FARPROC p_waveOutUnprepareHeader = nullptr;
FARPROC p_waveOutWrite = nullptr;
FARPROC p_wid32Message = nullptr;
FARPROC p_wod32Message = nullptr;

static void ensure_real_winmm() {
    if (g_real_winmm) return;
    wchar_t sys_dir[MAX_PATH]{};
    GetSystemDirectoryW(sys_dir, MAX_PATH);
    std::wstring path = std::wstring(sys_dir) + L"\\winmm.dll";
    g_real_winmm = LoadLibraryW(path.c_str());
    if (!g_real_winmm) return;
    p_CloseDriver = GetProcAddress(g_real_winmm, "CloseDriver");
    p_DefDriverProc = GetProcAddress(g_real_winmm, "DefDriverProc");
    p_DriverCallback = GetProcAddress(g_real_winmm, "DriverCallback");
    p_DrvGetModuleHandle = GetProcAddress(g_real_winmm, "DrvGetModuleHandle");
    p_GetDriverModuleHandle = GetProcAddress(g_real_winmm, "GetDriverModuleHandle");
    p_NotifyCallbackData = GetProcAddress(g_real_winmm, "NotifyCallbackData");
    p_OpenDriver = GetProcAddress(g_real_winmm, "OpenDriver");
    p_PlaySound = GetProcAddress(g_real_winmm, "PlaySound");
    p_PlaySoundA = GetProcAddress(g_real_winmm, "PlaySoundA");
    p_PlaySoundW = GetProcAddress(g_real_winmm, "PlaySoundW");
    p_SendDriverMessage = GetProcAddress(g_real_winmm, "SendDriverMessage");
    p_WOW32DriverCallback = GetProcAddress(g_real_winmm, "WOW32DriverCallback");
    p_WOW32ResolveMultiMediaHandle = GetProcAddress(g_real_winmm, "WOW32ResolveMultiMediaHandle");
    p_WOWAppExit = GetProcAddress(g_real_winmm, "WOWAppExit");
    p_aux32Message = GetProcAddress(g_real_winmm, "aux32Message");
    p_auxGetDevCapsA = GetProcAddress(g_real_winmm, "auxGetDevCapsA");
    p_auxGetDevCapsW = GetProcAddress(g_real_winmm, "auxGetDevCapsW");
    p_auxGetNumDevs = GetProcAddress(g_real_winmm, "auxGetNumDevs");
    p_auxGetVolume = GetProcAddress(g_real_winmm, "auxGetVolume");
    p_auxOutMessage = GetProcAddress(g_real_winmm, "auxOutMessage");
    p_auxSetVolume = GetProcAddress(g_real_winmm, "auxSetVolume");
    p_joy32Message = GetProcAddress(g_real_winmm, "joy32Message");
    p_joyConfigChanged = GetProcAddress(g_real_winmm, "joyConfigChanged");
    p_joyGetDevCapsA = GetProcAddress(g_real_winmm, "joyGetDevCapsA");
    p_joyGetDevCapsW = GetProcAddress(g_real_winmm, "joyGetDevCapsW");
    p_joyGetNumDevs = GetProcAddress(g_real_winmm, "joyGetNumDevs");
    p_joyGetPos = GetProcAddress(g_real_winmm, "joyGetPos");
    p_joyGetPosEx = GetProcAddress(g_real_winmm, "joyGetPosEx");
    p_joyGetThreshold = GetProcAddress(g_real_winmm, "joyGetThreshold");
    p_joyReleaseCapture = GetProcAddress(g_real_winmm, "joyReleaseCapture");
    p_joySetCapture = GetProcAddress(g_real_winmm, "joySetCapture");
    p_joySetThreshold = GetProcAddress(g_real_winmm, "joySetThreshold");
    p_mci32Message = GetProcAddress(g_real_winmm, "mci32Message");
    p_mciDriverNotify = GetProcAddress(g_real_winmm, "mciDriverNotify");
    p_mciDriverYield = GetProcAddress(g_real_winmm, "mciDriverYield");
    p_mciExecute = GetProcAddress(g_real_winmm, "mciExecute");
    p_mciFreeCommandResource = GetProcAddress(g_real_winmm, "mciFreeCommandResource");
    p_mciGetCreatorTask = GetProcAddress(g_real_winmm, "mciGetCreatorTask");
    p_mciGetDeviceIDA = GetProcAddress(g_real_winmm, "mciGetDeviceIDA");
    p_mciGetDeviceIDFromElementIDA = GetProcAddress(g_real_winmm, "mciGetDeviceIDFromElementIDA");
    p_mciGetDeviceIDFromElementIDW = GetProcAddress(g_real_winmm, "mciGetDeviceIDFromElementIDW");
    p_mciGetDeviceIDW = GetProcAddress(g_real_winmm, "mciGetDeviceIDW");
    p_mciGetDriverData = GetProcAddress(g_real_winmm, "mciGetDriverData");
    p_mciGetErrorStringA = GetProcAddress(g_real_winmm, "mciGetErrorStringA");
    p_mciGetErrorStringW = GetProcAddress(g_real_winmm, "mciGetErrorStringW");
    p_mciGetYieldProc = GetProcAddress(g_real_winmm, "mciGetYieldProc");
    p_mciLoadCommandResource = GetProcAddress(g_real_winmm, "mciLoadCommandResource");
    p_mciSendCommandA = GetProcAddress(g_real_winmm, "mciSendCommandA");
    p_mciSendCommandW = GetProcAddress(g_real_winmm, "mciSendCommandW");
    p_mciSendStringA = GetProcAddress(g_real_winmm, "mciSendStringA");
    p_mciSendStringW = GetProcAddress(g_real_winmm, "mciSendStringW");
    p_mciSetDriverData = GetProcAddress(g_real_winmm, "mciSetDriverData");
    p_mciSetYieldProc = GetProcAddress(g_real_winmm, "mciSetYieldProc");
    p_mid32Message = GetProcAddress(g_real_winmm, "mid32Message");
    p_midiConnect = GetProcAddress(g_real_winmm, "midiConnect");
    p_midiDisconnect = GetProcAddress(g_real_winmm, "midiDisconnect");
    p_midiInAddBuffer = GetProcAddress(g_real_winmm, "midiInAddBuffer");
    p_midiInClose = GetProcAddress(g_real_winmm, "midiInClose");
    p_midiInGetDevCapsA = GetProcAddress(g_real_winmm, "midiInGetDevCapsA");
    p_midiInGetDevCapsW = GetProcAddress(g_real_winmm, "midiInGetDevCapsW");
    p_midiInGetErrorTextA = GetProcAddress(g_real_winmm, "midiInGetErrorTextA");
    p_midiInGetErrorTextW = GetProcAddress(g_real_winmm, "midiInGetErrorTextW");
    p_midiInGetID = GetProcAddress(g_real_winmm, "midiInGetID");
    p_midiInGetNumDevs = GetProcAddress(g_real_winmm, "midiInGetNumDevs");
    p_midiInMessage = GetProcAddress(g_real_winmm, "midiInMessage");
    p_midiInOpen = GetProcAddress(g_real_winmm, "midiInOpen");
    p_midiInPrepareHeader = GetProcAddress(g_real_winmm, "midiInPrepareHeader");
    p_midiInReset = GetProcAddress(g_real_winmm, "midiInReset");
    p_midiInStart = GetProcAddress(g_real_winmm, "midiInStart");
    p_midiInStop = GetProcAddress(g_real_winmm, "midiInStop");
    p_midiInUnprepareHeader = GetProcAddress(g_real_winmm, "midiInUnprepareHeader");
    p_midiOutCacheDrumPatches = GetProcAddress(g_real_winmm, "midiOutCacheDrumPatches");
    p_midiOutCachePatches = GetProcAddress(g_real_winmm, "midiOutCachePatches");
    p_midiOutClose = GetProcAddress(g_real_winmm, "midiOutClose");
    p_midiOutGetDevCapsA = GetProcAddress(g_real_winmm, "midiOutGetDevCapsA");
    p_midiOutGetDevCapsW = GetProcAddress(g_real_winmm, "midiOutGetDevCapsW");
    p_midiOutGetErrorTextA = GetProcAddress(g_real_winmm, "midiOutGetErrorTextA");
    p_midiOutGetErrorTextW = GetProcAddress(g_real_winmm, "midiOutGetErrorTextW");
    p_midiOutGetID = GetProcAddress(g_real_winmm, "midiOutGetID");
    p_midiOutGetNumDevs = GetProcAddress(g_real_winmm, "midiOutGetNumDevs");
    p_midiOutGetVolume = GetProcAddress(g_real_winmm, "midiOutGetVolume");
    p_midiOutLongMsg = GetProcAddress(g_real_winmm, "midiOutLongMsg");
    p_midiOutMessage = GetProcAddress(g_real_winmm, "midiOutMessage");
    p_midiOutOpen = GetProcAddress(g_real_winmm, "midiOutOpen");
    p_midiOutPrepareHeader = GetProcAddress(g_real_winmm, "midiOutPrepareHeader");
    p_midiOutReset = GetProcAddress(g_real_winmm, "midiOutReset");
    p_midiOutSetVolume = GetProcAddress(g_real_winmm, "midiOutSetVolume");
    p_midiOutShortMsg = GetProcAddress(g_real_winmm, "midiOutShortMsg");
    p_midiOutUnprepareHeader = GetProcAddress(g_real_winmm, "midiOutUnprepareHeader");
    p_midiStreamClose = GetProcAddress(g_real_winmm, "midiStreamClose");
    p_midiStreamOpen = GetProcAddress(g_real_winmm, "midiStreamOpen");
    p_midiStreamOut = GetProcAddress(g_real_winmm, "midiStreamOut");
    p_midiStreamPause = GetProcAddress(g_real_winmm, "midiStreamPause");
    p_midiStreamPosition = GetProcAddress(g_real_winmm, "midiStreamPosition");
    p_midiStreamProperty = GetProcAddress(g_real_winmm, "midiStreamProperty");
    p_midiStreamRestart = GetProcAddress(g_real_winmm, "midiStreamRestart");
    p_midiStreamStop = GetProcAddress(g_real_winmm, "midiStreamStop");
    p_mixerClose = GetProcAddress(g_real_winmm, "mixerClose");
    p_mixerGetControlDetailsA = GetProcAddress(g_real_winmm, "mixerGetControlDetailsA");
    p_mixerGetControlDetailsW = GetProcAddress(g_real_winmm, "mixerGetControlDetailsW");
    p_mixerGetDevCapsA = GetProcAddress(g_real_winmm, "mixerGetDevCapsA");
    p_mixerGetDevCapsW = GetProcAddress(g_real_winmm, "mixerGetDevCapsW");
    p_mixerGetID = GetProcAddress(g_real_winmm, "mixerGetID");
    p_mixerGetLineControlsA = GetProcAddress(g_real_winmm, "mixerGetLineControlsA");
    p_mixerGetLineControlsW = GetProcAddress(g_real_winmm, "mixerGetLineControlsW");
    p_mixerGetLineInfoA = GetProcAddress(g_real_winmm, "mixerGetLineInfoA");
    p_mixerGetLineInfoW = GetProcAddress(g_real_winmm, "mixerGetLineInfoW");
    p_mixerGetNumDevs = GetProcAddress(g_real_winmm, "mixerGetNumDevs");
    p_mixerMessage = GetProcAddress(g_real_winmm, "mixerMessage");
    p_mixerOpen = GetProcAddress(g_real_winmm, "mixerOpen");
    p_mixerSetControlDetails = GetProcAddress(g_real_winmm, "mixerSetControlDetails");
    p_mmDrvInstall = GetProcAddress(g_real_winmm, "mmDrvInstall");
    p_mmGetCurrentTask = GetProcAddress(g_real_winmm, "mmGetCurrentTask");
    p_mmTaskBlock = GetProcAddress(g_real_winmm, "mmTaskBlock");
    p_mmTaskCreate = GetProcAddress(g_real_winmm, "mmTaskCreate");
    p_mmTaskSignal = GetProcAddress(g_real_winmm, "mmTaskSignal");
    p_mmTaskYield = GetProcAddress(g_real_winmm, "mmTaskYield");
    p_mmioAdvance = GetProcAddress(g_real_winmm, "mmioAdvance");
    p_mmioAscend = GetProcAddress(g_real_winmm, "mmioAscend");
    p_mmioClose = GetProcAddress(g_real_winmm, "mmioClose");
    p_mmioCreateChunk = GetProcAddress(g_real_winmm, "mmioCreateChunk");
    p_mmioDescend = GetProcAddress(g_real_winmm, "mmioDescend");
    p_mmioFlush = GetProcAddress(g_real_winmm, "mmioFlush");
    p_mmioGetInfo = GetProcAddress(g_real_winmm, "mmioGetInfo");
    p_mmioInstallIOProcA = GetProcAddress(g_real_winmm, "mmioInstallIOProcA");
    p_mmioInstallIOProcW = GetProcAddress(g_real_winmm, "mmioInstallIOProcW");
    p_mmioOpenA = GetProcAddress(g_real_winmm, "mmioOpenA");
    p_mmioOpenW = GetProcAddress(g_real_winmm, "mmioOpenW");
    p_mmioRead = GetProcAddress(g_real_winmm, "mmioRead");
    p_mmioRenameA = GetProcAddress(g_real_winmm, "mmioRenameA");
    p_mmioRenameW = GetProcAddress(g_real_winmm, "mmioRenameW");
    p_mmioSeek = GetProcAddress(g_real_winmm, "mmioSeek");
    p_mmioSendMessage = GetProcAddress(g_real_winmm, "mmioSendMessage");
    p_mmioSetBuffer = GetProcAddress(g_real_winmm, "mmioSetBuffer");
    p_mmioSetInfo = GetProcAddress(g_real_winmm, "mmioSetInfo");
    p_mmioStringToFOURCCA = GetProcAddress(g_real_winmm, "mmioStringToFOURCCA");
    p_mmioStringToFOURCCW = GetProcAddress(g_real_winmm, "mmioStringToFOURCCW");
    p_mmioWrite = GetProcAddress(g_real_winmm, "mmioWrite");
    p_mmsystemGetVersion = GetProcAddress(g_real_winmm, "mmsystemGetVersion");
    p_mod32Message = GetProcAddress(g_real_winmm, "mod32Message");
    p_mxd32Message = GetProcAddress(g_real_winmm, "mxd32Message");
    p_sndPlaySoundA = GetProcAddress(g_real_winmm, "sndPlaySoundA");
    p_sndPlaySoundW = GetProcAddress(g_real_winmm, "sndPlaySoundW");
    p_tid32Message = GetProcAddress(g_real_winmm, "tid32Message");
    p_timeBeginPeriod = GetProcAddress(g_real_winmm, "timeBeginPeriod");
    p_timeEndPeriod = GetProcAddress(g_real_winmm, "timeEndPeriod");
    p_timeGetDevCaps = GetProcAddress(g_real_winmm, "timeGetDevCaps");
    p_timeGetSystemTime = GetProcAddress(g_real_winmm, "timeGetSystemTime");
    p_timeGetTime = GetProcAddress(g_real_winmm, "timeGetTime");
    p_timeKillEvent = GetProcAddress(g_real_winmm, "timeKillEvent");
    p_timeSetEvent = GetProcAddress(g_real_winmm, "timeSetEvent");
    p_waveInAddBuffer = GetProcAddress(g_real_winmm, "waveInAddBuffer");
    p_waveInClose = GetProcAddress(g_real_winmm, "waveInClose");
    p_waveInGetDevCapsA = GetProcAddress(g_real_winmm, "waveInGetDevCapsA");
    p_waveInGetDevCapsW = GetProcAddress(g_real_winmm, "waveInGetDevCapsW");
    p_waveInGetErrorTextA = GetProcAddress(g_real_winmm, "waveInGetErrorTextA");
    p_waveInGetErrorTextW = GetProcAddress(g_real_winmm, "waveInGetErrorTextW");
    p_waveInGetID = GetProcAddress(g_real_winmm, "waveInGetID");
    p_waveInGetNumDevs = GetProcAddress(g_real_winmm, "waveInGetNumDevs");
    p_waveInGetPosition = GetProcAddress(g_real_winmm, "waveInGetPosition");
    p_waveInMessage = GetProcAddress(g_real_winmm, "waveInMessage");
    p_waveInOpen = GetProcAddress(g_real_winmm, "waveInOpen");
    p_waveInPrepareHeader = GetProcAddress(g_real_winmm, "waveInPrepareHeader");
    p_waveInReset = GetProcAddress(g_real_winmm, "waveInReset");
    p_waveInStart = GetProcAddress(g_real_winmm, "waveInStart");
    p_waveInStop = GetProcAddress(g_real_winmm, "waveInStop");
    p_waveInUnprepareHeader = GetProcAddress(g_real_winmm, "waveInUnprepareHeader");
    p_waveOutBreakLoop = GetProcAddress(g_real_winmm, "waveOutBreakLoop");
    p_waveOutClose = GetProcAddress(g_real_winmm, "waveOutClose");
    p_waveOutGetDevCapsA = GetProcAddress(g_real_winmm, "waveOutGetDevCapsA");
    p_waveOutGetDevCapsW = GetProcAddress(g_real_winmm, "waveOutGetDevCapsW");
    p_waveOutGetErrorTextA = GetProcAddress(g_real_winmm, "waveOutGetErrorTextA");
    p_waveOutGetErrorTextW = GetProcAddress(g_real_winmm, "waveOutGetErrorTextW");
    p_waveOutGetID = GetProcAddress(g_real_winmm, "waveOutGetID");
    p_waveOutGetNumDevs = GetProcAddress(g_real_winmm, "waveOutGetNumDevs");
    p_waveOutGetPitch = GetProcAddress(g_real_winmm, "waveOutGetPitch");
    p_waveOutGetPlaybackRate = GetProcAddress(g_real_winmm, "waveOutGetPlaybackRate");
    p_waveOutGetPosition = GetProcAddress(g_real_winmm, "waveOutGetPosition");
    p_waveOutGetVolume = GetProcAddress(g_real_winmm, "waveOutGetVolume");
    p_waveOutMessage = GetProcAddress(g_real_winmm, "waveOutMessage");
    p_waveOutOpen = GetProcAddress(g_real_winmm, "waveOutOpen");
    p_waveOutPause = GetProcAddress(g_real_winmm, "waveOutPause");
    p_waveOutPrepareHeader = GetProcAddress(g_real_winmm, "waveOutPrepareHeader");
    p_waveOutReset = GetProcAddress(g_real_winmm, "waveOutReset");
    p_waveOutRestart = GetProcAddress(g_real_winmm, "waveOutRestart");
    p_waveOutSetPitch = GetProcAddress(g_real_winmm, "waveOutSetPitch");
    p_waveOutSetPlaybackRate = GetProcAddress(g_real_winmm, "waveOutSetPlaybackRate");
    p_waveOutSetVolume = GetProcAddress(g_real_winmm, "waveOutSetVolume");
    p_waveOutUnprepareHeader = GetProcAddress(g_real_winmm, "waveOutUnprepareHeader");
    p_waveOutWrite = GetProcAddress(g_real_winmm, "waveOutWrite");
    p_wid32Message = GetProcAddress(g_real_winmm, "wid32Message");
    p_wod32Message = GetProcAddress(g_real_winmm, "wod32Message");
}

__declspec(naked) void _proxy_CloseDriver() { __asm { jmp dword ptr [p_CloseDriver] } }
__declspec(naked) void _proxy_DefDriverProc() { __asm { jmp dword ptr [p_DefDriverProc] } }
__declspec(naked) void _proxy_DriverCallback() { __asm { jmp dword ptr [p_DriverCallback] } }
__declspec(naked) void _proxy_DrvGetModuleHandle() { __asm { jmp dword ptr [p_DrvGetModuleHandle] } }
__declspec(naked) void _proxy_GetDriverModuleHandle() { __asm { jmp dword ptr [p_GetDriverModuleHandle] } }
__declspec(naked) void _proxy_NotifyCallbackData() { __asm { jmp dword ptr [p_NotifyCallbackData] } }
__declspec(naked) void _proxy_OpenDriver() { __asm { jmp dword ptr [p_OpenDriver] } }
__declspec(naked) void _proxy_PlaySound() { __asm { jmp dword ptr [p_PlaySound] } }
__declspec(naked) void _proxy_PlaySoundA() { __asm { jmp dword ptr [p_PlaySoundA] } }
__declspec(naked) void _proxy_PlaySoundW() { __asm { jmp dword ptr [p_PlaySoundW] } }
__declspec(naked) void _proxy_SendDriverMessage() { __asm { jmp dword ptr [p_SendDriverMessage] } }
__declspec(naked) void _proxy_WOW32DriverCallback() { __asm { jmp dword ptr [p_WOW32DriverCallback] } }
__declspec(naked) void _proxy_WOW32ResolveMultiMediaHandle() { __asm { jmp dword ptr [p_WOW32ResolveMultiMediaHandle] } }
__declspec(naked) void _proxy_WOWAppExit() { __asm { jmp dword ptr [p_WOWAppExit] } }
__declspec(naked) void _proxy_aux32Message() { __asm { jmp dword ptr [p_aux32Message] } }
__declspec(naked) void _proxy_auxGetDevCapsA() { __asm { jmp dword ptr [p_auxGetDevCapsA] } }
__declspec(naked) void _proxy_auxGetDevCapsW() { __asm { jmp dword ptr [p_auxGetDevCapsW] } }
__declspec(naked) void _proxy_auxGetNumDevs() { __asm { jmp dword ptr [p_auxGetNumDevs] } }
__declspec(naked) void _proxy_auxGetVolume() { __asm { jmp dword ptr [p_auxGetVolume] } }
__declspec(naked) void _proxy_auxOutMessage() { __asm { jmp dword ptr [p_auxOutMessage] } }
__declspec(naked) void _proxy_auxSetVolume() { __asm { jmp dword ptr [p_auxSetVolume] } }
__declspec(naked) void _proxy_joy32Message() { __asm { jmp dword ptr [p_joy32Message] } }
__declspec(naked) void _proxy_joyConfigChanged() { __asm { jmp dword ptr [p_joyConfigChanged] } }
__declspec(naked) void _proxy_joyGetDevCapsA() { __asm { jmp dword ptr [p_joyGetDevCapsA] } }
__declspec(naked) void _proxy_joyGetDevCapsW() { __asm { jmp dword ptr [p_joyGetDevCapsW] } }
__declspec(naked) void _proxy_joyGetNumDevs() { __asm { jmp dword ptr [p_joyGetNumDevs] } }
__declspec(naked) void _proxy_joyGetPos() { __asm { jmp dword ptr [p_joyGetPos] } }
__declspec(naked) void _proxy_joyGetPosEx() { __asm { jmp dword ptr [p_joyGetPosEx] } }
__declspec(naked) void _proxy_joyGetThreshold() { __asm { jmp dword ptr [p_joyGetThreshold] } }
__declspec(naked) void _proxy_joyReleaseCapture() { __asm { jmp dword ptr [p_joyReleaseCapture] } }
__declspec(naked) void _proxy_joySetCapture() { __asm { jmp dword ptr [p_joySetCapture] } }
__declspec(naked) void _proxy_joySetThreshold() { __asm { jmp dword ptr [p_joySetThreshold] } }
__declspec(naked) void _proxy_mci32Message() { __asm { jmp dword ptr [p_mci32Message] } }
__declspec(naked) void _proxy_mciDriverNotify() { __asm { jmp dword ptr [p_mciDriverNotify] } }
__declspec(naked) void _proxy_mciDriverYield() { __asm { jmp dword ptr [p_mciDriverYield] } }
__declspec(naked) void _proxy_mciExecute() { __asm { jmp dword ptr [p_mciExecute] } }
__declspec(naked) void _proxy_mciFreeCommandResource() { __asm { jmp dword ptr [p_mciFreeCommandResource] } }
__declspec(naked) void _proxy_mciGetCreatorTask() { __asm { jmp dword ptr [p_mciGetCreatorTask] } }
__declspec(naked) void _proxy_mciGetDeviceIDA() { __asm { jmp dword ptr [p_mciGetDeviceIDA] } }
__declspec(naked) void _proxy_mciGetDeviceIDFromElementIDA() { __asm { jmp dword ptr [p_mciGetDeviceIDFromElementIDA] } }
__declspec(naked) void _proxy_mciGetDeviceIDFromElementIDW() { __asm { jmp dword ptr [p_mciGetDeviceIDFromElementIDW] } }
__declspec(naked) void _proxy_mciGetDeviceIDW() { __asm { jmp dword ptr [p_mciGetDeviceIDW] } }
__declspec(naked) void _proxy_mciGetDriverData() { __asm { jmp dword ptr [p_mciGetDriverData] } }
__declspec(naked) void _proxy_mciGetErrorStringA() { __asm { jmp dword ptr [p_mciGetErrorStringA] } }
__declspec(naked) void _proxy_mciGetErrorStringW() { __asm { jmp dword ptr [p_mciGetErrorStringW] } }
__declspec(naked) void _proxy_mciGetYieldProc() { __asm { jmp dword ptr [p_mciGetYieldProc] } }
__declspec(naked) void _proxy_mciLoadCommandResource() { __asm { jmp dword ptr [p_mciLoadCommandResource] } }
__declspec(naked) void _proxy_mciSendCommandA() { __asm { jmp dword ptr [p_mciSendCommandA] } }
__declspec(naked) void _proxy_mciSendCommandW() { __asm { jmp dword ptr [p_mciSendCommandW] } }
__declspec(naked) void _proxy_mciSendStringA() { __asm { jmp dword ptr [p_mciSendStringA] } }
__declspec(naked) void _proxy_mciSendStringW() { __asm { jmp dword ptr [p_mciSendStringW] } }
__declspec(naked) void _proxy_mciSetDriverData() { __asm { jmp dword ptr [p_mciSetDriverData] } }
__declspec(naked) void _proxy_mciSetYieldProc() { __asm { jmp dword ptr [p_mciSetYieldProc] } }
__declspec(naked) void _proxy_mid32Message() { __asm { jmp dword ptr [p_mid32Message] } }
__declspec(naked) void _proxy_midiConnect() { __asm { jmp dword ptr [p_midiConnect] } }
__declspec(naked) void _proxy_midiDisconnect() { __asm { jmp dword ptr [p_midiDisconnect] } }
__declspec(naked) void _proxy_midiInAddBuffer() { __asm { jmp dword ptr [p_midiInAddBuffer] } }
__declspec(naked) void _proxy_midiInClose() { __asm { jmp dword ptr [p_midiInClose] } }
__declspec(naked) void _proxy_midiInGetDevCapsA() { __asm { jmp dword ptr [p_midiInGetDevCapsA] } }
__declspec(naked) void _proxy_midiInGetDevCapsW() { __asm { jmp dword ptr [p_midiInGetDevCapsW] } }
__declspec(naked) void _proxy_midiInGetErrorTextA() { __asm { jmp dword ptr [p_midiInGetErrorTextA] } }
__declspec(naked) void _proxy_midiInGetErrorTextW() { __asm { jmp dword ptr [p_midiInGetErrorTextW] } }
__declspec(naked) void _proxy_midiInGetID() { __asm { jmp dword ptr [p_midiInGetID] } }
__declspec(naked) void _proxy_midiInGetNumDevs() { __asm { jmp dword ptr [p_midiInGetNumDevs] } }
__declspec(naked) void _proxy_midiInMessage() { __asm { jmp dword ptr [p_midiInMessage] } }
__declspec(naked) void _proxy_midiInOpen() { __asm { jmp dword ptr [p_midiInOpen] } }
__declspec(naked) void _proxy_midiInPrepareHeader() { __asm { jmp dword ptr [p_midiInPrepareHeader] } }
__declspec(naked) void _proxy_midiInReset() { __asm { jmp dword ptr [p_midiInReset] } }
__declspec(naked) void _proxy_midiInStart() { __asm { jmp dword ptr [p_midiInStart] } }
__declspec(naked) void _proxy_midiInStop() { __asm { jmp dword ptr [p_midiInStop] } }
__declspec(naked) void _proxy_midiInUnprepareHeader() { __asm { jmp dword ptr [p_midiInUnprepareHeader] } }
__declspec(naked) void _proxy_midiOutCacheDrumPatches() { __asm { jmp dword ptr [p_midiOutCacheDrumPatches] } }
__declspec(naked) void _proxy_midiOutCachePatches() { __asm { jmp dword ptr [p_midiOutCachePatches] } }
__declspec(naked) void _proxy_midiOutClose() { __asm { jmp dword ptr [p_midiOutClose] } }
__declspec(naked) void _proxy_midiOutGetDevCapsA() { __asm { jmp dword ptr [p_midiOutGetDevCapsA] } }
__declspec(naked) void _proxy_midiOutGetDevCapsW() { __asm { jmp dword ptr [p_midiOutGetDevCapsW] } }
__declspec(naked) void _proxy_midiOutGetErrorTextA() { __asm { jmp dword ptr [p_midiOutGetErrorTextA] } }
__declspec(naked) void _proxy_midiOutGetErrorTextW() { __asm { jmp dword ptr [p_midiOutGetErrorTextW] } }
__declspec(naked) void _proxy_midiOutGetID() { __asm { jmp dword ptr [p_midiOutGetID] } }
__declspec(naked) void _proxy_midiOutGetNumDevs() { __asm { jmp dword ptr [p_midiOutGetNumDevs] } }
__declspec(naked) void _proxy_midiOutGetVolume() { __asm { jmp dword ptr [p_midiOutGetVolume] } }
__declspec(naked) void _proxy_midiOutLongMsg() { __asm { jmp dword ptr [p_midiOutLongMsg] } }
__declspec(naked) void _proxy_midiOutMessage() { __asm { jmp dword ptr [p_midiOutMessage] } }
__declspec(naked) void _proxy_midiOutOpen() { __asm { jmp dword ptr [p_midiOutOpen] } }
__declspec(naked) void _proxy_midiOutPrepareHeader() { __asm { jmp dword ptr [p_midiOutPrepareHeader] } }
__declspec(naked) void _proxy_midiOutReset() { __asm { jmp dword ptr [p_midiOutReset] } }
__declspec(naked) void _proxy_midiOutSetVolume() { __asm { jmp dword ptr [p_midiOutSetVolume] } }
__declspec(naked) void _proxy_midiOutShortMsg() { __asm { jmp dword ptr [p_midiOutShortMsg] } }
__declspec(naked) void _proxy_midiOutUnprepareHeader() { __asm { jmp dword ptr [p_midiOutUnprepareHeader] } }
__declspec(naked) void _proxy_midiStreamClose() { __asm { jmp dword ptr [p_midiStreamClose] } }
__declspec(naked) void _proxy_midiStreamOpen() { __asm { jmp dword ptr [p_midiStreamOpen] } }
__declspec(naked) void _proxy_midiStreamOut() { __asm { jmp dword ptr [p_midiStreamOut] } }
__declspec(naked) void _proxy_midiStreamPause() { __asm { jmp dword ptr [p_midiStreamPause] } }
__declspec(naked) void _proxy_midiStreamPosition() { __asm { jmp dword ptr [p_midiStreamPosition] } }
__declspec(naked) void _proxy_midiStreamProperty() { __asm { jmp dword ptr [p_midiStreamProperty] } }
__declspec(naked) void _proxy_midiStreamRestart() { __asm { jmp dword ptr [p_midiStreamRestart] } }
__declspec(naked) void _proxy_midiStreamStop() { __asm { jmp dword ptr [p_midiStreamStop] } }
__declspec(naked) void _proxy_mixerClose() { __asm { jmp dword ptr [p_mixerClose] } }
__declspec(naked) void _proxy_mixerGetControlDetailsA() { __asm { jmp dword ptr [p_mixerGetControlDetailsA] } }
__declspec(naked) void _proxy_mixerGetControlDetailsW() { __asm { jmp dword ptr [p_mixerGetControlDetailsW] } }
__declspec(naked) void _proxy_mixerGetDevCapsA() { __asm { jmp dword ptr [p_mixerGetDevCapsA] } }
__declspec(naked) void _proxy_mixerGetDevCapsW() { __asm { jmp dword ptr [p_mixerGetDevCapsW] } }
__declspec(naked) void _proxy_mixerGetID() { __asm { jmp dword ptr [p_mixerGetID] } }
__declspec(naked) void _proxy_mixerGetLineControlsA() { __asm { jmp dword ptr [p_mixerGetLineControlsA] } }
__declspec(naked) void _proxy_mixerGetLineControlsW() { __asm { jmp dword ptr [p_mixerGetLineControlsW] } }
__declspec(naked) void _proxy_mixerGetLineInfoA() { __asm { jmp dword ptr [p_mixerGetLineInfoA] } }
__declspec(naked) void _proxy_mixerGetLineInfoW() { __asm { jmp dword ptr [p_mixerGetLineInfoW] } }
__declspec(naked) void _proxy_mixerGetNumDevs() { __asm { jmp dword ptr [p_mixerGetNumDevs] } }
__declspec(naked) void _proxy_mixerMessage() { __asm { jmp dword ptr [p_mixerMessage] } }
__declspec(naked) void _proxy_mixerOpen() { __asm { jmp dword ptr [p_mixerOpen] } }
__declspec(naked) void _proxy_mixerSetControlDetails() { __asm { jmp dword ptr [p_mixerSetControlDetails] } }
__declspec(naked) void _proxy_mmDrvInstall() { __asm { jmp dword ptr [p_mmDrvInstall] } }
__declspec(naked) void _proxy_mmGetCurrentTask() { __asm { jmp dword ptr [p_mmGetCurrentTask] } }
__declspec(naked) void _proxy_mmTaskBlock() { __asm { jmp dword ptr [p_mmTaskBlock] } }
__declspec(naked) void _proxy_mmTaskCreate() { __asm { jmp dword ptr [p_mmTaskCreate] } }
__declspec(naked) void _proxy_mmTaskSignal() { __asm { jmp dword ptr [p_mmTaskSignal] } }
__declspec(naked) void _proxy_mmTaskYield() { __asm { jmp dword ptr [p_mmTaskYield] } }
__declspec(naked) void _proxy_mmioAdvance() { __asm { jmp dword ptr [p_mmioAdvance] } }
__declspec(naked) void _proxy_mmioAscend() { __asm { jmp dword ptr [p_mmioAscend] } }
__declspec(naked) void _proxy_mmioClose() { __asm { jmp dword ptr [p_mmioClose] } }
__declspec(naked) void _proxy_mmioCreateChunk() { __asm { jmp dword ptr [p_mmioCreateChunk] } }
__declspec(naked) void _proxy_mmioDescend() { __asm { jmp dword ptr [p_mmioDescend] } }
__declspec(naked) void _proxy_mmioFlush() { __asm { jmp dword ptr [p_mmioFlush] } }
__declspec(naked) void _proxy_mmioGetInfo() { __asm { jmp dword ptr [p_mmioGetInfo] } }
__declspec(naked) void _proxy_mmioInstallIOProcA() { __asm { jmp dword ptr [p_mmioInstallIOProcA] } }
__declspec(naked) void _proxy_mmioInstallIOProcW() { __asm { jmp dword ptr [p_mmioInstallIOProcW] } }
__declspec(naked) void _proxy_mmioOpenA() { __asm { jmp dword ptr [p_mmioOpenA] } }
__declspec(naked) void _proxy_mmioOpenW() { __asm { jmp dword ptr [p_mmioOpenW] } }
__declspec(naked) void _proxy_mmioRead() { __asm { jmp dword ptr [p_mmioRead] } }
__declspec(naked) void _proxy_mmioRenameA() { __asm { jmp dword ptr [p_mmioRenameA] } }
__declspec(naked) void _proxy_mmioRenameW() { __asm { jmp dword ptr [p_mmioRenameW] } }
__declspec(naked) void _proxy_mmioSeek() { __asm { jmp dword ptr [p_mmioSeek] } }
__declspec(naked) void _proxy_mmioSendMessage() { __asm { jmp dword ptr [p_mmioSendMessage] } }
__declspec(naked) void _proxy_mmioSetBuffer() { __asm { jmp dword ptr [p_mmioSetBuffer] } }
__declspec(naked) void _proxy_mmioSetInfo() { __asm { jmp dword ptr [p_mmioSetInfo] } }
__declspec(naked) void _proxy_mmioStringToFOURCCA() { __asm { jmp dword ptr [p_mmioStringToFOURCCA] } }
__declspec(naked) void _proxy_mmioStringToFOURCCW() { __asm { jmp dword ptr [p_mmioStringToFOURCCW] } }
__declspec(naked) void _proxy_mmioWrite() { __asm { jmp dword ptr [p_mmioWrite] } }
__declspec(naked) void _proxy_mmsystemGetVersion() { __asm { jmp dword ptr [p_mmsystemGetVersion] } }
__declspec(naked) void _proxy_mod32Message() { __asm { jmp dword ptr [p_mod32Message] } }
__declspec(naked) void _proxy_mxd32Message() { __asm { jmp dword ptr [p_mxd32Message] } }
__declspec(naked) void _proxy_sndPlaySoundA() { __asm { jmp dword ptr [p_sndPlaySoundA] } }
__declspec(naked) void _proxy_sndPlaySoundW() { __asm { jmp dword ptr [p_sndPlaySoundW] } }
__declspec(naked) void _proxy_tid32Message() { __asm { jmp dword ptr [p_tid32Message] } }
__declspec(naked) void _proxy_timeBeginPeriod() { __asm { jmp dword ptr [p_timeBeginPeriod] } }
__declspec(naked) void _proxy_timeEndPeriod() { __asm { jmp dword ptr [p_timeEndPeriod] } }
__declspec(naked) void _proxy_timeGetDevCaps() { __asm { jmp dword ptr [p_timeGetDevCaps] } }
__declspec(naked) void _proxy_timeGetSystemTime() { __asm { jmp dword ptr [p_timeGetSystemTime] } }
__declspec(naked) void _proxy_timeGetTime() { __asm { jmp dword ptr [p_timeGetTime] } }
__declspec(naked) void _proxy_timeKillEvent() { __asm { jmp dword ptr [p_timeKillEvent] } }
__declspec(naked) void _proxy_timeSetEvent() { __asm { jmp dword ptr [p_timeSetEvent] } }
__declspec(naked) void _proxy_waveInAddBuffer() { __asm { jmp dword ptr [p_waveInAddBuffer] } }
__declspec(naked) void _proxy_waveInClose() { __asm { jmp dword ptr [p_waveInClose] } }
__declspec(naked) void _proxy_waveInGetDevCapsA() { __asm { jmp dword ptr [p_waveInGetDevCapsA] } }
__declspec(naked) void _proxy_waveInGetDevCapsW() { __asm { jmp dword ptr [p_waveInGetDevCapsW] } }
__declspec(naked) void _proxy_waveInGetErrorTextA() { __asm { jmp dword ptr [p_waveInGetErrorTextA] } }
__declspec(naked) void _proxy_waveInGetErrorTextW() { __asm { jmp dword ptr [p_waveInGetErrorTextW] } }
__declspec(naked) void _proxy_waveInGetID() { __asm { jmp dword ptr [p_waveInGetID] } }
__declspec(naked) void _proxy_waveInGetNumDevs() { __asm { jmp dword ptr [p_waveInGetNumDevs] } }
__declspec(naked) void _proxy_waveInGetPosition() { __asm { jmp dword ptr [p_waveInGetPosition] } }
__declspec(naked) void _proxy_waveInMessage() { __asm { jmp dword ptr [p_waveInMessage] } }
__declspec(naked) void _proxy_waveInOpen() { __asm { jmp dword ptr [p_waveInOpen] } }
__declspec(naked) void _proxy_waveInPrepareHeader() { __asm { jmp dword ptr [p_waveInPrepareHeader] } }
__declspec(naked) void _proxy_waveInReset() { __asm { jmp dword ptr [p_waveInReset] } }
__declspec(naked) void _proxy_waveInStart() { __asm { jmp dword ptr [p_waveInStart] } }
__declspec(naked) void _proxy_waveInStop() { __asm { jmp dword ptr [p_waveInStop] } }
__declspec(naked) void _proxy_waveInUnprepareHeader() { __asm { jmp dword ptr [p_waveInUnprepareHeader] } }
__declspec(naked) void _proxy_waveOutBreakLoop() { __asm { jmp dword ptr [p_waveOutBreakLoop] } }
__declspec(naked) void _proxy_waveOutClose() { __asm { jmp dword ptr [p_waveOutClose] } }
__declspec(naked) void _proxy_waveOutGetDevCapsA() { __asm { jmp dword ptr [p_waveOutGetDevCapsA] } }
__declspec(naked) void _proxy_waveOutGetDevCapsW() { __asm { jmp dword ptr [p_waveOutGetDevCapsW] } }
__declspec(naked) void _proxy_waveOutGetErrorTextA() { __asm { jmp dword ptr [p_waveOutGetErrorTextA] } }
__declspec(naked) void _proxy_waveOutGetErrorTextW() { __asm { jmp dword ptr [p_waveOutGetErrorTextW] } }
__declspec(naked) void _proxy_waveOutGetID() { __asm { jmp dword ptr [p_waveOutGetID] } }
__declspec(naked) void _proxy_waveOutGetNumDevs() { __asm { jmp dword ptr [p_waveOutGetNumDevs] } }
__declspec(naked) void _proxy_waveOutGetPitch() { __asm { jmp dword ptr [p_waveOutGetPitch] } }
__declspec(naked) void _proxy_waveOutGetPlaybackRate() { __asm { jmp dword ptr [p_waveOutGetPlaybackRate] } }
__declspec(naked) void _proxy_waveOutGetPosition() { __asm { jmp dword ptr [p_waveOutGetPosition] } }
__declspec(naked) void _proxy_waveOutGetVolume() { __asm { jmp dword ptr [p_waveOutGetVolume] } }
__declspec(naked) void _proxy_waveOutMessage() { __asm { jmp dword ptr [p_waveOutMessage] } }
__declspec(naked) void _proxy_waveOutOpen() { __asm { jmp dword ptr [p_waveOutOpen] } }
__declspec(naked) void _proxy_waveOutPause() { __asm { jmp dword ptr [p_waveOutPause] } }
__declspec(naked) void _proxy_waveOutPrepareHeader() { __asm { jmp dword ptr [p_waveOutPrepareHeader] } }
__declspec(naked) void _proxy_waveOutReset() { __asm { jmp dword ptr [p_waveOutReset] } }
__declspec(naked) void _proxy_waveOutRestart() { __asm { jmp dword ptr [p_waveOutRestart] } }
__declspec(naked) void _proxy_waveOutSetPitch() { __asm { jmp dword ptr [p_waveOutSetPitch] } }
__declspec(naked) void _proxy_waveOutSetPlaybackRate() { __asm { jmp dword ptr [p_waveOutSetPlaybackRate] } }
__declspec(naked) void _proxy_waveOutSetVolume() { __asm { jmp dword ptr [p_waveOutSetVolume] } }
__declspec(naked) void _proxy_waveOutUnprepareHeader() { __asm { jmp dword ptr [p_waveOutUnprepareHeader] } }
__declspec(naked) void _proxy_waveOutWrite() { __asm { jmp dword ptr [p_waveOutWrite] } }
__declspec(naked) void _proxy_wid32Message() { __asm { jmp dword ptr [p_wid32Message] } }
__declspec(naked) void _proxy_wod32Message() { __asm { jmp dword ptr [p_wod32Message] } }
} // extern "C"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        ensure_real_winmm();
        trigger_mod_init_once();
    } else if (reason == DLL_PROCESS_DETACH) {
        hm2coop::core::shutdown_mod();
        if (g_real_winmm) {
            FreeLibrary(g_real_winmm);
            g_real_winmm = nullptr;
        }
    }
    return TRUE;
}
