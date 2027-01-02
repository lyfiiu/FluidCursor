#Requires -Version 5.1
# Static guard for the PR #106 cleanup ported onto v2.9.0:
#   - the preset menu spells out the 20-preset limit and keeps the save row disabled at the cap
#   - the limit key exists in all eight bundled catalogs with a real translation
#   - the dead tray preset commands / profile action ids stay deleted
#   - every key left in the catalogs is still referenced by src/ or tests/ (no dead copy)
#   - all eight catalogs carry the same key set and stay UTF-8 without BOM, LF-only
# It opens no windows and does not run the app.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$failures = 0
$checks = 0

function Check([bool]$ok, [string]$message) {
    $script:checks++
    if (-not $ok) {
        $script:failures++
        Write-Host ("FAIL: " + $message) -ForegroundColor Red
    }
}

$locales = @('en', 'zh-CN', 'de', 'es', 'fr', 'it', 'pt', 'ru')
$utf8 = New-Object System.Text.UTF8Encoding($false)
$limitKey = 'Preset limit reached (20) - delete one to save a new preset'
$saveKey = '+ Save current as new preset...'

# Reads the string value of one flat "key": "value" line from a catalog, or $null.
function ReadCatalogValue([string[]]$lines, [string]$jsonKey) {
    $prefix = '  ' + (ConvertTo-Json $jsonKey -Compress) + ': '
    foreach ($line in $lines) {
        if ($line.StartsWith($prefix, [System.StringComparison]::Ordinal)) {
            $value = $line.Substring($prefix.Length)
            if ($value.EndsWith(',')) { $value = $value.Substring(0, $value.Length - 1) }
            if ($value.Length -ge 2 -and $value.StartsWith('"') -and $value.EndsWith('"')) {
                return $value.Substring(1, $value.Length - 2)
            }
            return $null
        }
    }
    return $null
}

# Reads every "key" (first string on a flat catalog line) in file order.
function ReadCatalogKeys([string[]]$lines) {
    $keys = New-Object System.Collections.Generic.List[string]
    foreach ($line in $lines) {
        if (-not $line.StartsWith('  "', [System.StringComparison]::Ordinal)) { continue }
        $i = $line.IndexOf('"') + 1
        $sb = New-Object System.Text.StringBuilder
        while ($i -lt $line.Length) {
            $c = $line[$i]
            if ($c -eq '\') { [void]$sb.Append($line.Substring($i, 2)); $i += 2; continue }
            if ($c -eq '"') { break }
            [void]$sb.Append($c)
            $i++
        }
        $keys.Add($sb.ToString())
    }
    return $keys
}

$englishValue = $null
$englishKeys = $null
foreach ($id in $locales) {
    $path = Join-Path $root ("locales\" + $id + ".json")
    Check (Test-Path -LiteralPath $path) ("locale file exists: " + $id)
    if (-not (Test-Path -LiteralPath $path)) { continue }
    $bytes = [System.IO.File]::ReadAllBytes($path)
    $hasBom = ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF)
    Check (-not $hasBom) ("no UTF-8 BOM: " + $id)
    $text = $utf8.GetString($bytes)
    Check (-not $text.Contains("`r")) ("LF line endings: " + $id)
    $lines = $text -split "`n"
    Check ($lines[0].Trim() -eq '{' -and $lines[$lines.Length - 2].Trim() -eq '}') ("braced object: " + $id)
    $keys = ReadCatalogKeys $lines
    Check ($keys.Count -gt 200) ("catalog has a full key set: " + $id)
    $unique = @($keys | Group-Object -CaseSensitive | Where-Object { $_.Count -gt 1 })
    Check ($unique.Count -eq 0) ("no duplicate keys: " + $id)
    if ($id -eq 'en') { $englishKeys = $keys } else {
        $same = ($keys.Count -eq $englishKeys.Count)
        if ($same) {
            for ($i = 0; $i -lt $keys.Count; $i++) {
                if ($keys[$i] -cne $englishKeys[$i]) { $same = $false; break }
            }
        }
        Check $same ("same key set and order as en: " + $id)
    }
    $save = ReadCatalogValue $lines $saveKey
    Check ($null -ne $save -and $save.Trim().Length -gt 0) ("save row text present in " + $id)
    $raw = ReadCatalogValue $lines $limitKey
    Check ($null -ne $raw) ("limit key present in " + $id + ": " + $limitKey)
    if ($null -ne $raw) {
        Check ($raw.Trim().Length -gt 0) ("non-empty limit text in " + $id)
        if ($id -eq 'en') { $englishValue = $raw }
        elseif ($null -ne $englishValue) {
            Check ($raw -cne $englishValue) ("limit text is translated in " + $id)
        }
    }
}
Check ($null -ne $englishValue -and $englishValue -ceq $limitKey) "English catalog maps the limit key to itself"

# --- Source guard: current ShowPresetMenu implementation (v2.9.0 structure) ---
$settingsSource = [System.IO.File]::ReadAllText((Join-Path $root "src\settings_ui.cpp"), $utf8)
$configH = [System.IO.File]::ReadAllText((Join-Path $root "src\config.h"), $utf8)
$trayH = [System.IO.File]::ReadAllText((Join-Path $root "src\tray_ui.h"), $utf8)
$mainSource = [System.IO.File]::ReadAllText((Join-Path $root "src\main.cpp"), $utf8)

$menuStart = $settingsSource.IndexOf('void SettingsUI::ShowPresetMenu(const RECT& anchor) {')
Check ($menuStart -ge 0) "settings_ui.cpp still defines ShowPresetMenu"
$menuEnd = $settingsSource.IndexOf('void SettingsUI::ShowExclusionsMenu', $menuStart)
Check ($menuEnd -gt $menuStart) "ShowPresetMenu body is bounded"
if ($menuStart -ge 0 -and $menuEnd -gt $menuStart) {
    $menu = $settingsSource.Substring($menuStart, $menuEnd - $menuStart)
    $limitAt = $menu.IndexOf('const bool presetLimitReached = saved.size() >= kMaxUserPresets;')
    $saveAt = $menu.IndexOf('FluentMenuItem::Action(300, fc::i18n::Tr(L"+ Save current as new preset..."), false, !presetLimitReached)')
    $headerAt = $menu.IndexOf('FluentMenuItem::Header(fc::i18n::Tr(L"Preset limit reached (20) - delete one to save a new preset"))')
    Check ($limitAt -ge 0) "limit is derived from kMaxUserPresets"
    Check ($saveAt -gt $limitAt) "save row is disabled from the shared limit flag"
    Check ($headerAt -gt $saveAt) "limit header follows the disabled save row"
    Check ($menu.Contains('if (presetLimitReached) {')) "limit header only appears at the cap"
    Check (-not $menu.Contains('saved.size() < 20')) "no hard-coded 20 left in the save-row enable check"
    # v2.9.0 behaviors must survive the port.
    Check ($menu.Contains('TrackFluentPopupMenu(hwnd_, items, pt, false, 232, dpi_)')) "Fluent popup menu (v2.9.0) kept"
    Check ($menu.Contains('ShowFluentInputDialog(')) "Fluent name input dialog (v2.9.0) kept"
    Check ($menu.Contains('ShowFluentMessageBox(')) "Fluent confirmation dialog (v2.9.0) kept"
    Check ($menu.Contains('PresetConfirmPrompt(L"Delete this saved preset?"')) "delete confirmation kept"
    Check ($menu.Contains('trailingGlyph2 = L''' + [char]0x21BB + '''')) "overwrite glyph row kept"
    Check ($menu.Contains('trailingGlyph = L''' + [char]0x00D7 + '''')) "delete glyph row kept"
}
$maxDef = [regex]::Match($configH, 'inline constexpr size_t kMaxUserPresets = (\d+);')
Check ($maxDef.Success) "kMaxUserPresets is defined in config.h"
Check ($maxDef.Success -and $maxDef.Groups[1].Value -eq '20') "kMaxUserPresets is 20"
Check ($configH.Contains('(settings_ui.cpp disables "+ Save current as new preset..." at the')) "config.h documents the disabled save row"

# --- Dead code stays deleted ---
foreach ($name in @('CMD_PRESET_MIST', 'CMD_PRESET_SKYDIVE', 'CMD_PRESET_OBSIDIAN', 'CMD_PRESET_PURE',
                    'CMD_PRESET_CUSTOM', 'CMD_PRESET_INVERT')) {
    $src = $trayH + "`n" + $mainSource + "`n" + $settingsSource
    Check (-not $src.Contains($name)) ("dead tray command removed: " + $name)
}
foreach ($name in @('ACT_SAVE_PROFILE', 'ACT_LOAD_PROFILE', 'ACT_CLEAR_PROFILE')) {
    Check (-not $settingsSource.Contains($name)) ("dead profile action id removed: " + $name)
}
Check (-not $settingsSource.Contains('SaveCurrentToProfile();' + "`n" + '            NotifyConfigChanged')) "dead save-profile handler removed"
Check ($configH.Contains('void SaveCurrentToProfile();') -and $configH.Contains('bool ApplySavedProfile();') -and $configH.Contains('void ClearSavedProfile();')) "retained profile APIs still declared"
Check ($trayH.Contains('CMD_STYLE_SKYDIVE') -and $mainSource.Contains('case CMD_STYLE_SKYDIVE:')) "live tray style commands kept"
Check ($settingsSource.Contains('ShowPresetMenu(item.rect);')) "presets button still opens the menu"

# --- No dead copy: every catalog key is still referenced by src/ or tests/ ---
$sources = New-Object System.Text.StringBuilder
foreach ($dir in @('src', 'tests')) {
    $full = Join-Path $root $dir
    foreach ($file in Get-ChildItem -LiteralPath $full -Recurse -File) {
        if ($file.Extension -notin @('.cpp', '.h', '.hpp', '.inl')) { continue }
        [void]$sources.Append([System.IO.File]::ReadAllText($file.FullName, $utf8))
        [void]$sources.Append("`n")
    }
}
$sourceText = $sources.ToString()
$dead = New-Object System.Collections.Generic.List[string]
foreach ($key in $englishKeys) {
    if ($key -eq '__name') { continue }
    if ($sourceText.Contains($key)) { continue }
    $escaped = $key.Replace('\', '\\').Replace('"', '\"').Replace("`n", '\n').Replace("`t", '\t')
    if ($sourceText.Contains($escaped)) { continue }
    $dead.Add($key)
}
Check ($dead.Count -eq 0) ("no unreferenced catalog keys (dead: " + ($dead -join ' | ') + ")")

Write-Host ("Preset menu cleanup checks: " + $checks + " checks, " + $failures + " failures")
if ($failures -gt 0) { exit 1 }
Write-Host "Preset menu cleanup checks passed"
exit 0
