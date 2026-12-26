#pragma once

#include <Windows.h>
#include <string>

namespace fc {

class UIAccessInstaller {
public:
    static bool IsProcessElevated();
    static bool IsInstalledInProgramFiles();
    static bool IsPathInProgramFiles(const std::wstring& path);
    static bool IsInstalledBySetup(const std::wstring& exeDir);

    // Relaunch helper via UAC ("runas") to run --install-uiaccess / --uninstall-uiaccess / --disable-uiaccess
    static bool LaunchElevatedInstall(HWND parentHwnd);
    static bool LaunchElevatedUninstall(HWND parentHwnd);
    static bool LaunchElevatedDisableInPlace(HWND parentHwnd);

    // In-place elevated helpers (caller must already be elevated):
    // Embeds uiAccess="true" manifest + signs targetExe with local cert (only inside Program Files).
    static bool ConfigureUIAccessInPlace(const std::wstring& targetExe);
    // Restores uiAccess="false" manifest, removes signature, and deletes the local UIAccess cert.
    static bool DisableUIAccessInPlace(const std::wstring& targetExe);
    // Removes local UIAccess self-signed cert and restores native Windows cursors (used by Setup Uninstall).
    static void CleanupLocalUIAccessCertAndCursors();

    // Launches exePath non-elevated via explorer.exe so Windows grants TokenUIAccess = 1.
    static bool LaunchNonElevatedViaExplorer(const std::wstring& exePath, bool openSettings = false);

    // Executed inside elevated --install-uiaccess / --uninstall-uiaccess / --disable-uiaccess worker process.
    // Embeds uiAccess="true" manifest directly via Win32 UpdateResourceW (ZERO Windows SDK / mt.exe needed!),
    // signs with a local-only self-signed code-signing cert trusted in LocalMachine\Root & TrustedPublisher,
    // installs to C:\Program Files\FluidCursor, and launches the UIAccess instance.
    static int RunElevatedInstall(const std::wstring& sourceExePath, DWORD callerPid);
    static int RunElevatedUninstall(DWORD callerPid);
    static int RunElevatedDisableInPlace(const std::wstring& targetExePath, DWORD callerPid);
};

} // namespace fc
