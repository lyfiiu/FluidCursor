#include "localization.h"
#include "uiaccess_installer.h"
#include "cursor_guard.h"
#include "fluent_menu.h"
#include "tray_ui.h"

#include <cwctype>
#include <filesystem>
#include <ole2.h>
#include <objbase.h>
#include <shellapi.h>
#include <exdisp.h>
#include <shldisp.h>
#include <shlobj.h>
#include <string>
#include <vector>

namespace fc {

namespace {

constexpr wchar_t kSetupUninstallRegKey[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{7A9E4C1B-5F82-4D9E-A3E1-8C4B6D2E9F10}_is1";

constexpr const char* kUIAccessManifestXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n"
    "  <dependency>\r\n"
    "    <dependentAssembly>\r\n"
    "      <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
    "version=\"6.0.0.0\" processorArchitecture=\"amd64\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>\r\n"
    "    </dependentAssembly>\r\n"
    "  </dependency>\r\n"
    "  <trustInfo xmlns=\"urn:schemas-microsoft-com:asm.v3\">\r\n"
    "    <security>\r\n"
    "      <requestedPrivileges>\r\n"
    "        <requestedExecutionLevel level=\"asInvoker\" uiAccess=\"true\"/>\r\n"
    "      </requestedPrivileges>\r\n"
    "    </security>\r\n"
    "  </trustInfo>\r\n"
    "</assembly>\r\n";

constexpr const char* kStandardManifestXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n"
    "  <dependency>\r\n"
    "    <dependentAssembly>\r\n"
    "      <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
    "version=\"6.0.0.0\" processorArchitecture=\"amd64\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>\r\n"
    "    </dependentAssembly>\r\n"
    "  </dependency>\r\n"
    "  <trustInfo xmlns=\"urn:schemas-microsoft-com:asm.v3\">\r\n"
    "    <security>\r\n"
    "      <requestedPrivileges>\r\n"
    "        <requestedExecutionLevel level=\"asInvoker\" uiAccess=\"false\"/>\r\n"
    "      </requestedPrivileges>\r\n"
    "    </security>\r\n"
    "  </trustInfo>\r\n"
    "</assembly>\r\n";

std::wstring NormalizeWinPath(std::wstring p) {
    for (wchar_t& ch : p) {
        if (ch == L'/') ch = L'\\';
    }
    while (p.size() > 3 && p.back() == L'\\') {
        p.pop_back();
    }
    return p;
}

bool PathsEqualInsensitive(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(NormalizeWinPath(a).c_str(), NormalizeWinPath(b).c_str()) == 0;
}

bool IsUnderDirectory(const std::wstring& candidate, const std::wstring& baseDir) {
    std::wstring cand = NormalizeWinPath(candidate);
    std::wstring base = NormalizeWinPath(baseDir);
    if (base.empty() || cand.size() < base.size()) return false;
    if (_wcsnicmp(cand.c_str(), base.c_str(), base.size()) != 0) return false;
    return cand.size() == base.size() || cand[base.size()] == L'\\';
}

std::wstring EscapePsSingleQuoted(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 8);
    for (wchar_t ch : s) {
        if (ch == L'\'') out += L"''";
        else out.push_back(ch);
    }
    return out;
}

std::wstring GetProgramFilesInstallDir() {
    wchar_t pfBuf[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"ProgramFiles", pfBuf, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(pfBuf) : L"C:\\Program Files";
    return base + L"\\FluidCursor";
}

std::wstring DirOfPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : path.substr(0, pos);
}

// Both install_uiaccess.ps1 and the settings window use this installer.
// Treat an existing destination as authoritative, including unknown keys.
bool SeedInstallConfig(const std::wstring& source, const std::wstring& destination) {
    DWORD attrs = GetFileAttributesW(destination.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) return (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
    if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;

    if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // A standalone executable can start with defaults on its first run.
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    // Never overwrite a file created concurrently by another installer.
    if (CopyFileW(source.c_str(), destination.c_str(), TRUE)) return true;
    const DWORD error = GetLastError();
    return error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
}

// Strip any existing Authenticode signature before mutating PE resources (prevents broken signatures).
void StripAuthenticodeSignature(const std::wstring& exePath) {
    HMODULE hImgHlp = LoadLibraryW(L"imagehlp.dll");
    if (!hImgHlp) return;
    using EnumCertsFn = BOOL(WINAPI*)(HANDLE, DWORD, PDWORD, PDWORD, DWORD);
    using RemoveCertFn = BOOL(WINAPI*)(HANDLE, DWORD);
    auto pEnum = reinterpret_cast<EnumCertsFn>(GetProcAddress(hImgHlp, "ImageEnumerateCertificates"));
    auto pRemove = reinterpret_cast<RemoveCertFn>(GetProcAddress(hImgHlp, "ImageRemoveCertificate"));
    if (pEnum && pRemove) {
        HANDLE hFile = CreateFileW(
            exePath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile != INVALID_HANDLE_VALUE) {
            DWORD count = 0;
            if (pEnum(hFile, 0xFF /*CERT_SECTION_TYPE_ANY*/, &count, nullptr, 0) && count > 0) {
                for (DWORD i = count; i > 0; --i) {
                    pRemove(hFile, i - 1);
                }
            }
            CloseHandle(hFile);
        }
    }
    FreeLibrary(hImgHlp);
}

bool EmbedManifestInExe(const std::wstring& exePath, const char* manifestXml) {
    HANDLE hUpdate = BeginUpdateResourceW(exePath.c_str(), FALSE);
    if (!hUpdate) return false;

    const DWORD len = static_cast<DWORD>(std::strlen(manifestXml));
    BOOL ok = UpdateResourceW(
        hUpdate,
        RT_MANIFEST,
        MAKEINTRESOURCEW(1),
        MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
        const_cast<char*>(manifestXml),
        len);

    if (!ok) {
        EndUpdateResourceW(hUpdate, TRUE);
        return false;
    }
    return EndUpdateResourceW(hUpdate, FALSE) != FALSE;
}

bool RunHiddenPowerShellScript(const std::wstring& scriptText, DWORD& outExitCode) {
    wchar_t tempDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return false;

    std::wstring ps1Path = std::wstring(tempDir) + L"FluidCursor_uiaccess_helper_" +
                           std::to_wstring(GetCurrentProcessId()) + L".ps1";
    HANDLE hFile = CreateFileW(ps1Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    // Write UTF-8 with BOM so Windows PowerShell 5.1 reads any Unicode path cleanly
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, scriptText.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::vector<char> bytes;
    bytes.push_back(static_cast<char>(0xEF));
    bytes.push_back(static_cast<char>(0xBB));
    bytes.push_back(static_cast<char>(0xBF));
    if (utf8Len > 1) {
        size_t oldSz = bytes.size();
        bytes.resize(oldSz + static_cast<size_t>(utf8Len - 1));
        WideCharToMultiByte(CP_UTF8, 0, scriptText.c_str(), -1, bytes.data() + oldSz, utf8Len - 1, nullptr, nullptr);
    }
    DWORD written = 0;
    WriteFile(hFile, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(hFile);

    wchar_t sysDir[MAX_PATH]{};
    std::wstring psExe = L"powershell.exe";
    if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0) {
        std::wstring fullPs = std::wstring(sysDir) + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
        if (GetFileAttributesW(fullPs.c_str()) != INVALID_FILE_ATTRIBUTES) {
            psExe = fullPs;
        }
    }
    std::wstring cmd = L"\"" + psExe + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + ps1Path + L"\"";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    BOOL started = CreateProcessW(
        nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (!started) {
        DeleteFileW(ps1Path.c_str());
        return false;
    }

    WaitForSingleObject(pi.hProcess, 60000);
    outExitCode = 1;
    GetExitCodeProcess(pi.hProcess, &outExitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    DeleteFileW(ps1Path.c_str());
    return true;
}

void StopRunningFluidCursorInstances(DWORD skipPid) {
    // Gracefully signal existing FluidCursorHost to exit first so cursors restore cleanly
    if (HWND existing = FindWindowW(L"FluidCursorHostWindowClass", nullptr)) {
        DWORD hostPid = 0;
        GetWindowThreadProcessId(existing, &hostPid);
        if (hostPid != 0 && hostPid != skipPid && hostPid != GetCurrentProcessId()) {
            PostMessageW(existing, WM_CLOSE, 0, 0);
            HANDLE hProc = OpenProcess(SYNCHRONIZE, FALSE, hostPid);
            if (hProc) {
                WaitForSingleObject(hProc, 1500);
                CloseHandle(hProc);
            }
        }
    }
    if (skipPid != 0 && skipPid != GetCurrentProcessId()) {
        HANDLE hCaller = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, skipPid);
        if (hCaller) {
            if (WaitForSingleObject(hCaller, 800) == WAIT_TIMEOUT) {
                TerminateProcess(hCaller, 0);
                WaitForSingleObject(hCaller, 500);
            }
            CloseHandle(hCaller);
        }
    }
    CursorGuard::EmergencyRestoreSystemCursors();
}

bool WaitForExeWriteAccess(const std::wstring& exePath, int maxAttempts = 25) {
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        HANDLE h = CreateFileW(exePath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return true;
        }
        Sleep(160);
    }
    return false;
}

bool CopySelfToTempHelper(std::wstring& outTempExe) {
    wchar_t selfExe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, selfExe, MAX_PATH) == 0) return false;
    wchar_t tempDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return false;
    outTempExe = std::wstring(tempDir) + L"FluidCursor_uac_helper_" + std::to_wstring(GetCurrentProcessId()) + L".exe";
    return CopyFileW(selfExe, outTempExe.c_str(), FALSE) != FALSE;
}

} // namespace

bool UIAccessInstaller::IsProcessElevated() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) return false;
    TOKEN_ELEVATION elev{};
    DWORD retLen = 0;
    bool isElev = (GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &retLen) && elev.TokenIsElevated != 0);
    CloseHandle(hToken);
    return isElev;
}

bool UIAccessInstaller::IsUacLuaEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System",
            0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return true; // Assume enabled if policy key is unreadable
    }
    DWORD val = 1;
    DWORD sz = sizeof(val);
    LONG r = RegQueryValueExW(hKey, L"EnableLUA", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz);
    RegCloseKey(hKey);
    if (r == ERROR_SUCCESS) {
        return val != 0;
    }
    return true;
}

bool UIAccessInstaller::IsPathInProgramFiles(const std::wstring& path) {
    if (path.empty()) return false;
    wchar_t pfBuf[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"ProgramFiles", pfBuf, MAX_PATH);
    if (n > 0 && n < MAX_PATH && IsUnderDirectory(path, pfBuf)) return true;

    wchar_t pf86Buf[MAX_PATH]{};
    DWORD n86 = GetEnvironmentVariableW(L"ProgramFiles(x86)", pf86Buf, MAX_PATH);
    if (n86 > 0 && n86 < MAX_PATH && IsUnderDirectory(path, pf86Buf)) return true;

    return false;
}

bool UIAccessInstaller::IsInstalledInProgramFiles() {
    std::wstring target = GetProgramFilesInstallDir() + L"\\FluidCursor.exe";
    DWORD attr = GetFileAttributesW(target.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

bool UIAccessInstaller::IsInstalledBySetup(const std::wstring& exeDir) {
    if (exeDir.empty()) return false;
    std::wstring unins = NormalizeWinPath(exeDir) + L"\\unins000.exe";
    DWORD attr = GetFileAttributesW(unins.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return true;
    }

    auto checkKey = [&](HKEY root) -> bool {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, kSetupUninstallRegKey, 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
            return false;
        }
        wchar_t locBuf[MAX_PATH * 2]{};
        DWORD bytes = sizeof(locBuf);
        bool match = false;
        if (RegQueryValueExW(hKey, L"InstallLocation", nullptr, nullptr,
                             reinterpret_cast<BYTE*>(locBuf), &bytes) == ERROR_SUCCESS) {
            match = PathsEqualInsensitive(locBuf, exeDir);
        }
        RegCloseKey(hKey);
        return match;
    };
    return checkKey(HKEY_LOCAL_MACHINE) || checkKey(HKEY_CURRENT_USER);
}

bool UIAccessInstaller::LaunchNonElevatedViaExplorer(const std::wstring& exePath, bool openSettings) {
    // Drop a one-shot temp flag when requesting Settings on launch, then invoke the interactive
    // non-elevated Windows Shell so Appinfo genuinely grants TokenUIAccess = 1!
    if (openSettings) {
        wchar_t tempDir[MAX_PATH]{};
        if (GetTempPathW(MAX_PATH, tempDir) > 0) {
            std::wstring flagPath = std::wstring(tempDir) + L"FluidCursor_open_settings.flag";
            HANDLE hf = CreateFileW(flagPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        }
    }

    // Tier 1: Direct COM handoff via SWC_DESKTOP IShellDispatch2::ShellExecute (most reliable from elevated installers,
    // including Windows 11 26H2 where direct explorer.exe child spawns may not always bridge cleanly).
    const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool didCoInit = SUCCEEDED(hrCo);
    bool launched = false;
    if (didCoInit || hrCo == RPC_E_CHANGED_MODE) {
        IShellWindows* psw = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&psw))) && psw) {
            VARIANT vEmpty{};
            VariantInit(&vEmpty);
            long hwndDesk = 0;
            IDispatch* pDisp = nullptr;
            if (SUCCEEDED(psw->FindWindowSW(&vEmpty, &vEmpty, SWC_DESKTOP, &hwndDesk, SWFO_NEEDDISPATCH, &pDisp)) && pDisp) {
                IServiceProvider* psp = nullptr;
                if (SUCCEEDED(pDisp->QueryInterface(IID_PPV_ARGS(&psp))) && psp) {
                    IShellBrowser* psb = nullptr;
                    if (SUCCEEDED(psp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&psb))) && psb) {
                        IShellView* psv = nullptr;
                        if (SUCCEEDED(psb->QueryActiveShellView(&psv)) && psv) {
                            IDispatch* pBg = nullptr;
                            if (SUCCEEDED(psv->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&pBg))) && pBg) {
                                IShellFolderViewDual* psfv = nullptr;
                                if (SUCCEEDED(pBg->QueryInterface(IID_PPV_ARGS(&psfv))) && psfv) {
                                    IDispatch* pApp = nullptr;
                                    if (SUCCEEDED(psfv->get_Application(&pApp)) && pApp) {
                                        IShellDispatch2* psd = nullptr;
                                        if (SUCCEEDED(pApp->QueryInterface(IID_PPV_ARGS(&psd))) && psd) {
                                            BSTR bFile = SysAllocString(exePath.c_str());
                                            BSTR bDir = SysAllocString(DirOfPath(exePath).c_str());
                                            BSTR bOp = SysAllocString(L"open");
                                            VARIANT vArgs{}, vDir{}, vOp{}, vShow{};
                                            VariantInit(&vArgs);
                                            VariantInit(&vDir);
                                            VariantInit(&vOp);
                                            VariantInit(&vShow);
                                            vDir.vt = VT_BSTR; vDir.bstrVal = bDir;
                                            vOp.vt = VT_BSTR; vOp.bstrVal = bOp;
                                            vShow.vt = VT_I4; vShow.lVal = SW_SHOWNORMAL;
                                            if (bFile && SUCCEEDED(psd->ShellExecute(bFile, vArgs, vDir, vOp, vShow))) {
                                                launched = true;
                                            }
                                            if (bFile) SysFreeString(bFile);
                                            if (bDir) SysFreeString(bDir);
                                            if (bOp) SysFreeString(bOp);
                                            psd->Release();
                                        }
                                        pApp->Release();
                                    }
                                    psfv->Release();
                                }
                                pBg->Release();
                            }
                            psv->Release();
                        }
                        psb->Release();
                    }
                    psp->Release();
                }
                pDisp->Release();
            }
            psw->Release();
        }
        if (didCoInit) CoUninitialize();
    }
    if (launched) return true;

    std::wstring quoted = L"\"" + exePath + L"\"";
    HINSTANCE res = ShellExecuteW(nullptr, L"open", L"explorer.exe", quoted.c_str(),
                                  DirOfPath(exePath).c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) > 32) {
        return true;
    }
    HINSTANCE fb = ShellExecuteW(nullptr, L"open", exePath.c_str(), openSettings ? L"--settings" : nullptr,
                                 DirOfPath(exePath).c_str(), SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(fb) > 32;
}

bool UIAccessInstaller::ConfigureUIAccessInPlace(const std::wstring& targetExe) {
    // Windows refuses to launch uiAccess="true" executables outside trusted Program Files paths.
    if (!IsPathInProgramFiles(targetExe)) return false;

    // Never attempt to mutate our own currently executing image (Windows locks running EXEs).
    wchar_t selfBuf[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, selfBuf, MAX_PATH) > 0 && PathsEqualInsensitive(selfBuf, targetExe)) {
        return false;
    }

    DWORD attr = GetFileAttributesW(targetExe.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;

    // Stage manifest embedding + Authenticode signing on a sibling file in the same directory
    // BEFORE atomically replacing targetExe. This guarantees targetExe is NEVER left in a
    // half-modified (uiAccess="true" + unsigned) state that triggers ERROR_REFERRAL!
    const std::wstring stagedExe =
        DirOfPath(targetExe) + L"\\FluidCursor_uiaccess_stage_" + std::to_wstring(GetCurrentProcessId()) + L".exe";
    struct StageCleanup {
        std::wstring path;
        ~StageCleanup() {
            if (!path.empty()) DeleteFileW(path.c_str());
        }
    } cleanup{ stagedExe };

    bool stageCopied = false;
    for (int attempt = 0; attempt < 15; ++attempt) {
        if (CopyFileW(targetExe.c_str(), stagedExe.c_str(), FALSE)) {
            stageCopied = true;
            break;
        }
        Sleep(200);
    }
    if (!stageCopied) return false;

    WaitForExeWriteAccess(stagedExe);
    StripAuthenticodeSignature(stagedExe);

    // 1. Embed uiAccess="true" manifest directly on the staged binary via pure Win32 Resource API
    if (!EmbedManifestInExe(stagedExe, kUIAccessManifestXml)) {
        return false;
    }

    // Give Defender / filesystem filter drivers a brief beat after EndUpdateResourceW before signing
    WaitForExeWriteAccess(stagedExe);

    // 2. Create/reuse local-only self-signed code signing certificate & sign stagedExe with retry loop
    //    (retries transient IOException sharing violations when Windows Defender scans the freshly
    //     modified executable right after EndUpdateResourceW).
    std::wstring escapedStage = EscapePsSingleQuoted(stagedExe);
    std::wstring psScript =
        L"$ErrorActionPreference = 'Stop'\r\n"
        L"$target = '" + escapedStage + L"'\r\n"
        L"$subject = 'CN=FluidCursor Local UIAccess'\r\n"
        L"$now = Get-Date\r\n"
        L"$cert = Get-ChildItem Cert:\\LocalMachine\\My | Where-Object { $_.Subject -eq $subject -and $_.HasPrivateKey -and $_.NotAfter -gt $now } | Select-Object -First 1\r\n"
        L"if (-not $cert) {\r\n"
        L"  $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject "
        L"-CertStoreLocation 'Cert:\\LocalMachine\\My' -KeyAlgorithm RSA -KeyLength 2048 "
        L"-HashAlgorithm SHA256 -NotAfter $now.AddYears(5)\r\n"
        L"}\r\n"
        L"$tp = $cert.Thumbprint\r\n"
        L"$needRoot = -not (Get-ChildItem Cert:\\LocalMachine\\Root | Where-Object { $_.Thumbprint -eq $tp })\r\n"
        L"$needPub  = -not (Get-ChildItem Cert:\\LocalMachine\\TrustedPublisher | Where-Object { $_.Thumbprint -eq $tp })\r\n"
        L"if ($needRoot -or $needPub) {\r\n"
        L"  $cer = Join-Path $env:TEMP ('FluidCursor_LocalUIAccess_' + $PID + '.cer')\r\n"
        L"  Export-Certificate -Cert $cert -FilePath $cer -Force | Out-Null\r\n"
        L"  if ($needRoot) { Import-Certificate -FilePath $cer -CertStoreLocation 'Cert:\\LocalMachine\\Root' | Out-Null }\r\n"
        L"  if ($needPub)  { Import-Certificate -FilePath $cer -CertStoreLocation 'Cert:\\LocalMachine\\TrustedPublisher' | Out-Null }\r\n"
        L"  Remove-Item $cer -Force -ErrorAction SilentlyContinue\r\n"
        L"}\r\n"
        L"$signed = $false\r\n"
        L"$lastErr = ''\r\n"
        L"for ($attempt = 1; $attempt -le 20; $attempt++) {\r\n"
        L"  try {\r\n"
        L"    $sig = Set-AuthenticodeSignature -FilePath $target -Certificate $cert -HashAlgorithm SHA256\r\n"
        L"    if ($sig.Status -eq 'Valid') {\r\n"
        L"      $verify = Get-AuthenticodeSignature -FilePath $target\r\n"
        L"      if ($verify.Status -eq 'Valid') { $signed = $true; break }\r\n"
        L"      $lastErr = 'Verify status: ' + $verify.Status\r\n"
        L"    } else {\r\n"
        L"      $lastErr = 'Signature status: ' + $sig.Status + ' ' + $sig.StatusMessage\r\n"
        L"    }\r\n"
        L"  } catch {\r\n"
        L"    $lastErr = $_.Exception.Message\r\n"
        L"  }\r\n"
        L"  Start-Sleep -Milliseconds 300\r\n"
        L"}\r\n"
        L"if (-not $signed) { throw ('Failed to sign UIAccess binary: ' + $lastErr) }\r\n";

    DWORD psExit = 1;
    if (!RunHiddenPowerShellScript(psScript, psExit) || psExit != 0) {
        return false;
    }

    // 3. Atomically swap the fully signed UIAccess binary into targetExe (with retry against AV locks)
    for (int attempt = 0; attempt < 25; ++attempt) {
        if (MoveFileExW(stagedExe.c_str(), targetExe.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            cleanup.path.clear();
            return true;
        }
        Sleep(200);
    }
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (CopyFileW(stagedExe.c_str(), targetExe.c_str(), FALSE)) {
            return true;
        }
        Sleep(200);
    }
    return false;
}

void UIAccessInstaller::CleanupLocalUIAccessCertAndCursors() {
    std::wstring psScript =
        L"$ErrorActionPreference = 'SilentlyContinue'\r\n"
        L"$subject = 'CN=FluidCursor Local UIAccess'\r\n"
        L"foreach ($store in @('Cert:\\LocalMachine\\My', 'Cert:\\LocalMachine\\Root', 'Cert:\\LocalMachine\\TrustedPublisher')) {\r\n"
        L"  Get-ChildItem $store | Where-Object { $_.Subject -eq $subject } | ForEach-Object { Remove-Item $_.PSPath -Force }\r\n"
        L"}\r\n";
    DWORD psExit = 0;
    RunHiddenPowerShellScript(psScript, psExit);
    CursorGuard::EmergencyRestoreSystemCursors();
}

bool UIAccessInstaller::DisableUIAccessInPlace(const std::wstring& targetExe) {
    bool ok = true;
    if (!targetExe.empty()) {
        WaitForExeWriteAccess(targetExe);
        StripAuthenticodeSignature(targetExe);
        ok = EmbedManifestInExe(targetExe, kStandardManifestXml);
    }
    CleanupLocalUIAccessCertAndCursors();
    return ok;
}

bool UIAccessInstaller::LaunchElevatedInstall(HWND parentHwnd) {
    wchar_t selfExe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, selfExe, MAX_PATH) == 0) return false;

    // Copy helper binary to TEMP so in-place Program Files UIAccess enable never self-locks FluidCursor.exe.
    std::wstring helperExe;
    if (!CopySelfToTempHelper(helperExe)) {
        helperExe = selfExe;
    }

    std::wstring params = L"--install-uiaccess \"";
    params += selfExe;
    params += L"\" ";
    params += std::to_wstring(GetCurrentProcessId());

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.hwnd = parentHwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = helperExe.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;
    return ShellExecuteExW(&sei) != FALSE;
}

bool UIAccessInstaller::LaunchElevatedUninstall(HWND parentHwnd) {
    std::wstring tempExe;
    if (!CopySelfToTempHelper(tempExe)) return false;

    std::wstring params = L"--uninstall-uiaccess ";
    params += std::to_wstring(GetCurrentProcessId());

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.hwnd = parentHwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = tempExe.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;
    return ShellExecuteExW(&sei) != FALSE;
}

bool UIAccessInstaller::LaunchElevatedDisableInPlace(HWND parentHwnd) {
    wchar_t selfExe[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, selfExe, MAX_PATH) == 0) return false;

    std::wstring tempExe;
    if (!CopySelfToTempHelper(tempExe)) return false;

    std::wstring params = L"--disable-uiaccess \"";
    params += selfExe;
    params += L"\" ";
    params += std::to_wstring(GetCurrentProcessId());

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.hwnd = parentHwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = tempExe.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;
    return ShellExecuteExW(&sei) != FALSE;
}

int UIAccessInstaller::RunElevatedInstall(const std::wstring& sourceExePath, DWORD callerPid) {
    std::wstring srcExe = sourceExePath;
    if (srcExe.empty()) {
        wchar_t selfBuf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, selfBuf, MAX_PATH);
        srcExe = selfBuf;
    }

    const std::wstring installDir = IsPathInProgramFiles(srcExe) ? DirOfPath(srcExe) : GetProgramFilesInstallDir();
    const std::wstring targetExe = installDir + L"\\FluidCursor.exe";
    const std::wstring targetCfg = installDir + L"\\config.json";
    const std::wstring srcCfg = DirOfPath(srcExe) + L"\\config.json";

    const bool hadAutoStart = TrayUI::IsAutoStartEnabled();

    StopRunningFluidCursorInstances(callerPid);
    Sleep(250);

    CreateDirectoryW(installDir.c_str(), nullptr);

    if (!PathsEqualInsensitive(srcExe, targetExe)) {
        if (!SeedInstallConfig(srcCfg, targetCfg)) {
            ShowFluentMessageBox(nullptr, fc::i18n::Tr(L"Could not initialize config.json in the installation folder. Check file and folder permissions. Existing settings have not been overwritten."),
                        fc::i18n::Tr(L"FluidCursor system UI overlay installation failed"), MB_OK | MB_ICONERROR);
            return 4;
        }

        // Only replace the executable when copying from outside the install directory.
        bool copied = false;
        for (int attempt = 0; attempt < 10; ++attempt) {
            if (CopyFileW(srcExe.c_str(), targetExe.c_str(), FALSE)) {
                copied = true;
                break;
            }
            Sleep(250);
        }
        if (!copied) {
            ShowFluentMessageBox(nullptr, fc::i18n::Tr(L"Could not copy FluidCursor.exe to Program Files\\FluidCursor. Close the running instance and retry."),
                        fc::i18n::Tr(L"FluidCursor system UI overlay installation failed"), MB_OK | MB_ICONERROR);
            return 1;
        }

        // Also sync locale JSON files alongside the installed executable when present.
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path srcLocales = fs::path(DirOfPath(srcExe)) / L"locales";
        if (fs::is_directory(srcLocales, ec)) {
            fs::path dstLocales = fs::path(installDir) / L"locales";
            fs::create_directories(dstLocales, ec);
            for (const auto& entry : fs::directory_iterator(srcLocales, ec)) {
                if (entry.is_regular_file(ec) && entry.path().extension() == L".json") {
                    CopyFileW(entry.path().c_str(), (dstLocales / entry.path().filename()).c_str(), FALSE);
                }
            }
        }
    }

    if (!ConfigureUIAccessInPlace(targetExe)) {
        ShowFluentMessageBox(nullptr, fc::i18n::Tr(L"Could not create or use the local self-signed certificate. Check whether PowerShell is disabled by policy."),
                    fc::i18n::Tr(L"FluidCursor system UI overlay installation failed"), MB_OK | MB_ICONERROR);
        return 3;
    }

    // Keep AutoStart pointing at the installed UIAccess binary if user had AutoStart enabled
    if (hadAutoStart) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            std::wstring val = L"\"" + targetExe + L"\"";
            RegSetValueExW(hKey, L"FluidCursor", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(val.c_str()),
                           static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(hKey);
        }
    }

    // Drop a one-shot verification marker so the newly launched process immediately reports
    // if Windows refused TokenUIAccess (e.g. EnableLUA = 0 or elevated/Admin-mode launch).
    {
        wchar_t tempDir[MAX_PATH]{};
        if (GetTempPathW(MAX_PATH, tempDir) > 0) {
            std::wstring expectFlag = std::wstring(tempDir) + L"FluidCursor_expect_uiaccess.flag";
            HANDLE hf = CreateFileW(expectFlag.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        }
    }

    // Launch installed UIAccess binary cleanly (and open Settings so user immediately sees "Enabled"!)
    LaunchNonElevatedViaExplorer(targetExe, true);
    return 0;
}

int UIAccessInstaller::RunElevatedDisableInPlace(const std::wstring& targetExePath, DWORD callerPid) {
    StopRunningFluidCursorInstances(callerPid);
    Sleep(250);

    std::wstring targetExe = targetExePath;
    if (targetExe.empty()) {
        targetExe = GetProgramFilesInstallDir() + L"\\FluidCursor.exe";
    }

    if (!DisableUIAccessInPlace(targetExe)) {
        ShowFluentMessageBox(nullptr, fc::i18n::Tr(L"Could not write the UIAccess manifest. Check whether antivirus blocked writing to Program Files."),
                    fc::i18n::Tr(L"Disable system UI overlay"), MB_OK | MB_ICONERROR);
        return 2;
    }

    LaunchNonElevatedViaExplorer(targetExe, true);
    return 0;
}

int UIAccessInstaller::RunElevatedUninstall(DWORD callerPid) {
    StopRunningFluidCursorInstances(callerPid);
    Sleep(300);

    const std::wstring installDir = GetProgramFilesInstallDir();
    std::wstring escapedDir = EscapePsSingleQuoted(installDir);
    std::wstring psScript =
        L"$ErrorActionPreference = 'SilentlyContinue'\r\n"
        L"$dir = '" + escapedDir + L"'\r\n"
        L"if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }\r\n"
        L"$subject = 'CN=FluidCursor Local UIAccess'\r\n"
        L"foreach ($store in @('Cert:\\LocalMachine\\My', 'Cert:\\LocalMachine\\Root', 'Cert:\\LocalMachine\\TrustedPublisher')) {\r\n"
        L"  Get-ChildItem $store | Where-Object { $_.Subject -eq $subject } | ForEach-Object { Remove-Item $_.PSPath -Force }\r\n"
        L"}\r\n";

    DWORD psExit = 0;
    RunHiddenPowerShellScript(psScript, psExit);

    // Clear Run entry if it still pointed inside Program Files\FluidCursor
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ | KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        wchar_t valBuf[MAX_PATH * 2]{};
        DWORD bytes = sizeof(valBuf);
        if (RegQueryValueExW(hKey, L"FluidCursor", nullptr, nullptr, reinterpret_cast<BYTE*>(valBuf), &bytes) == ERROR_SUCCESS) {
            std::wstring cur(valBuf);
            if (cur.find(L"\\FluidCursor\\FluidCursor.exe") != std::wstring::npos &&
                cur.find(L"Program Files") != std::wstring::npos) {
                RegDeleteValueW(hKey, L"FluidCursor");
            }
        }
        RegCloseKey(hKey);
    }

    CursorGuard::EmergencyRestoreSystemCursors();
    ShowFluentMessageBox(nullptr,
                fc::i18n::Tr(L"The system UI overlay in Program Files and its locally trusted certificate have been removed."),
                fc::i18n::Tr(L"FluidCursor uninstall complete"), MB_OK | MB_ICONINFORMATION);
    return 0;
}

} // namespace fc
