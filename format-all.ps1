<#
.SYNOPSIS
    Format all C/C++ sources in the git repo using clang-format (.clang-format in repo root).

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\format-all.ps1
    .\format-all.ps1                    # format tracked files
    .\format-all.ps1 -IncludeUntracked  # also format new, not-yet-added files (slower)
    .\format-all.ps1 -DryRun            # only list files that would change
    .\format-all.ps1 -ClangFormat "C:\path\to\clang-format.exe"
#>
param(
    [string]$ClangFormat = "",
    [string[]]$Exclude = @("third_party", "external", "out", "build", "nlohmann/json.hpp"),
    [switch]$IncludeUntracked,
    [switch]$DryRun,
    [int]$BatchSize = 50
)

$ErrorActionPreference = "Stop"

# 1. Go to the git repo root
$root = git rev-parse --show-toplevel 2>$null
if (-not $root) { Write-Error "Not inside a git repository."; exit 1 }
Set-Location $root

if (-not (Test-Path ".clang-format")) {
    Write-Error ".clang-format not found in $root"
    exit 1
}

# 2. Locate clang-format.exe (parameter -> PATH -> VS Code cpptools)
if (-not $ClangFormat) {
    $cmd = Get-Command clang-format -ErrorAction SilentlyContinue
    if ($cmd) {
        $ClangFormat = $cmd.Source
    } else {
        $extRoots = @("$env:USERPROFILE\.vscode\extensions", "$env:USERPROFILE\.vscode-insiders\extensions") | Where-Object { Test-Path $_ }
        $dirs = foreach ($r in $extRoots) {
            Get-ChildItem -LiteralPath $r -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -like "ms-vscode.cpptools-*-win32-*" }
        }
        foreach ($d in ($dirs | Sort-Object Name -Descending)) {
            $hit = Get-ChildItem $d.FullName -Recurse -Filter clang-format.exe -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($hit) { $ClangFormat = $hit.FullName; break }
        }
    }
}
if (-not $ClangFormat -or -not (Test-Path $ClangFormat)) {
    Write-Error "clang-format.exe not found. Install LLVM or pass -ClangFormat <path>."
    exit 1
}
Write-Host "Using: $ClangFormat"

# 3. Collect files
Write-Host "Collecting files..."
$patterns = '*.cpp', '*.h', '*.hpp', '*.c', '*.cc', '*.cxx'
if ($IncludeUntracked) {
    $all = git ls-files -c -o --exclude-standard $patterns
} else {
    $all = git ls-files -c $patterns
}
$files = @($all | Where-Object {
    $f = $_
    # An Exclude entry can be a folder or file path, matched anywhere in the path
    -not ($Exclude | Where-Object {
        $f -like $_ -or $f -like "$_/*" -or $f -like "*/$_" -or $f -like "*/$_/*"
    })
})

if ($files.Count -eq 0) { Write-Host "No source files found."; exit 0 }
Write-Host "Files: $($files.Count)"

# 4. Run in batches
$bad = New-Object System.Collections.Generic.HashSet[string]
$failed = 0
for ($i = 0; $i -lt $files.Count; $i += $BatchSize) {
    $end = [Math]::Min($i + $BatchSize, $files.Count) - 1
    $batch = $files[$i..$end]

    if ($DryRun) {
        $out = & $ClangFormat --dry-run -style=file $batch 2>&1
        foreach ($line in $out) {
            if ("$line" -match '^(.+?):\d+:\d+: (warning|error)') { [void]$bad.Add($Matches[1]) }
        }
    } else {
        & $ClangFormat -i -style=file $batch
        if ($LASTEXITCODE -ne 0) { Write-Warning "Batch starting at file $i reported errors"; $failed++ }
    }
    Write-Host ("Progress: {0}/{1}" -f ($end + 1), $files.Count)
}

if ($DryRun) {
    $bad | Sort-Object | ForEach-Object { Write-Host "Needs format: $_" }
    Write-Host "Done. $($bad.Count) file(s) need formatting."
} else {
    Write-Host "Done. $failed batch(es) with errors. Review with: git diff"
}