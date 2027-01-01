#Requires -Version 5.1
# Static guard for the user-preset confirmation prompts (N2 same-name save, N5 delete / tray apply).
# It opens no windows: it checks that every prompt sentence passed to fc::i18n::Tr() in the
# sources exists in all eight bundled locales with a non-empty translation, that the English
# catalog maps each key to itself, and that the files stay UTF-8 without a BOM and LF-only.
# Strict JSON parsing of the catalogs is already covered by test_localization.ps1
# (localization.cpp ParseCatalog); PowerShell 5.1's ConvertFrom-Json cannot be used here because
# it treats keys case-insensitively and the existing catalogs hold "CAPS LOCK" and "Caps Lock".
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

# Sentences the confirmation boxes show. Keys are the English source text; "\n" below is the
# two-character escape that appears inside the C++ wide string literal (JSON holds real newlines).
$promptKeys = @(
    'A saved preset with this name already exists. Overwrite it with the current settings?',
    'Delete this saved preset?',
    'Delete preset',
    'Apply this saved preset? This replaces the current settings and clears the Undo history.',
    'Apply preset'
)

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

$locales = @('en', 'zh-CN', 'de', 'es', 'fr', 'it', 'pt', 'ru')
$utf8 = New-Object System.Text.UTF8Encoding($false)
$englishKeys = @{}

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
    $dupes = $lines | Where-Object { $_ -match '^  "' } | ForEach-Object { ($_ -split '"\s*:\s*', 2)[0] } |
        Group-Object -CaseSensitive | Where-Object { $_.Count -gt 1 }
    Check ($null -eq $dupes -or @($dupes).Count -eq 0) ("no duplicate keys: " + $id)
    foreach ($key in $promptKeys) {
        $jsonKey = $key.Replace('\n', "`n")
        $raw = ReadCatalogValue $lines $jsonKey
        Check ($null -ne $raw) ("key present in " + $id + ": " + $key)
        if ($null -eq $raw) { continue }
        Check ($raw.Trim().Length -gt 0) ("non-empty value in " + $id + ": " + $key)
        if ($id -eq 'en') {
            $englishKeys[$key] = $raw
        } elseif ($englishKeys.ContainsKey($key)) {
            Check ($raw -ne $englishKeys[$key]) ("translated (differs from English) in " + $id + ": " + $key)
        }
    }
}

# The sentences above must be the exact literals the sources hand to Tr(); if a prompt is
# reworded in code without updating the catalogs this fails.
$settingsSource = [System.IO.File]::ReadAllText((Join-Path $root "src\settings_ui.cpp"), $utf8)
$mainSource = [System.IO.File]::ReadAllText((Join-Path $root "src\main.cpp"), $utf8)
$allSource = $settingsSource + "`n" + $mainSource
foreach ($key in $promptKeys) {
    Check ($allSource.Contains('L"' + $key + '"')) ("source holds the literal: " + $key)
}
foreach ($key in @('A saved preset with this name already exists. Overwrite it with the current settings?',
                   'Delete this saved preset?')) {
    Check ($settingsSource.Contains('PresetConfirmPrompt(L"' + $key + '"')) ("settings prompt uses Tr() helper: " + $key)
}
foreach ($key in @('Delete preset', 'Save preset')) {
    Check ($settingsSource.Contains('fc::i18n::Tr(L"' + $key + '")')) ("settings prompt title uses Tr(): " + $key)
}
foreach ($key in @('Apply this saved preset? This replaces the current settings and clears the Undo history.',
                   'Apply preset')) {
    Check ($mainSource.Contains('fc::i18n::Tr(L"' + $key + '")')) ("tray prompt uses Tr(): " + $key)
}

# The confirmation points must precede the destructive call they guard.
$deleteAt = $settingsSource.IndexOf('L"Delete this saved preset?"')
$deleteCallAt = $settingsSource.IndexOf('currentCfg_.DeleteUserPreset(idx)')
Check ($deleteAt -ge 0) "settings_ui.cpp asks before deleting a saved preset"
Check ($deleteAt -ge 0 -and $deleteCallAt -gt $deleteAt) "delete prompt is evaluated before DeleteUserPreset"
$overwriteAt = $settingsSource.IndexOf('L"A saved preset with this name already exists. Overwrite it with the current settings?"')
$saveCallAt = $settingsSource.IndexOf('currentCfg_.SaveOrUpdateUserPreset(rawName)')
Check ($overwriteAt -ge 0) "settings_ui.cpp asks before replacing a same-name preset"
Check ($overwriteAt -ge 0 -and $saveCallAt -gt $overwriteAt) "overwrite prompt is evaluated before saving the preset"
$applyPromptAt = $mainSource.IndexOf('L"Apply this saved preset?')
$trayApplyAt = $mainSource.IndexOf('configMgr_->Mutable().ApplyUserPreset(idx)')
Check ($applyPromptAt -ge 0) "main.cpp asks before applying a preset from the tray"
Check ($applyPromptAt -ge 0 -and $trayApplyAt -gt $applyPromptAt) "tray apply prompt is evaluated before ApplyUserPreset"
# The menu still applies and overwrites without a prompt because Settings Undo covers them.
Check ($settingsSource.Contains('if (currentCfg_.ApplyUserPreset(cmd - 1)) {')) "menu apply remains direct (Undo covers it)"
Check (-not $settingsSource.Contains('ApplyUserPreset(cmd - 1)) {' + "`n" + '            MessageBoxW')) "menu apply has no prompt"

Write-Host ("User preset prompt checks: " + $checks + " checks, " + $failures + " failures")
if ($failures -gt 0) { exit 1 }
Write-Host "User preset prompt checks passed"
exit 0
