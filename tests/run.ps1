# Runs the tests of CPPActressMAS by hand on Windows (MSVC): configures and builds the msvc preset (without the MQTT and
# Zenoh transports), then runs the tests of the types given, or all of them.
#
# Usage: tests\run.ps1 [-Preset msvc|msvc-asan] [-Configuration Debug|Release] [type...]
#   type    unit, integration, network, characterization, iso, examples, rust or structure (the CTest labels,
#           tests\README.md)
#   msvc-asan  the same under AddressSanitizer: the tests load the ASan runtime of MSVC, found here and put on the PATH
# Outside a developer environment of Visual Studio, the script opens that of the latest Visual Studio first.
#
# Examples: tests\run.ps1                    every test, Debug
#           tests\run.ps1 unit iso           the unit and oracle tests
#           tests\run.ps1 -Configuration Release
#           tests\run.ps1 -Preset msvc-asan unit integration
# Preset and Configuration are named only: otherwise "unit iso" would bind to them by position
[CmdletBinding(PositionalBinding = $false)]
param(
	[string]$Preset = "msvc",
	[ValidateSet("Debug", "Release", "RelWithDebInfo")][string]$Configuration = "Debug",
	[Parameter(ValueFromRemainingArguments = $true)][string[]]$Types = @()
)
$ErrorActionPreference = "Stop"

# Every type of tests\README.md but perf: no preset of MSVC builds the benchmarks (support\check_test_types.cmake)
$s_types = @("unit", "integration", "network", "characterization", "iso", "examples", "rust", "structure")
foreach ($l_type in $Types) {
	if ($s_types -notcontains $l_type) {
		Write-Error "unknown type: $l_type (types: $($s_types -join ' '))"
	}
}

Set-Location (Split-Path -Parent $PSScriptRoot)
# The latest Visual Studio, the one CMake builds with
$l_vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$l_studio = & $l_vswhere -latest -products * -property installationPath
if (-not $l_studio) {
	Write-Error "no Visual Studio found by $l_vswhere"
}
# Its developer environment, unless one is open: the structure tests configure the core with Ninja, which finds MSVC,
# its headers and its libraries there only (support\check_release_flags.cmake)
if (-not $env:VSCMD_VER) {
	& (Join-Path $l_studio "Common7\Tools\Launch-VsDevShell.ps1") -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}
if ($Preset -like "*asan*") {
	# The runtime of the default toolset of that Visual Studio, for the host x64
	$l_toolset = (Get-Content (Join-Path $l_studio "VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt")).Trim()
	$l_bin = Join-Path $l_studio "VC\Tools\MSVC\$l_toolset\bin\Hostx64\x64"
	if (-not (Test-Path (Join-Path $l_bin "clang_rt.asan_dynamic-x86_64.dll"))) {
		Write-Error "no ASan runtime of MSVC in $l_bin"
	}
	$env:PATH = "$l_bin;$env:PATH"
}
cmake --preset $Preset -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build --preset $Preset --config $Configuration
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Types.Count -eq 0) {
	ctest --preset $Preset -C $Configuration
} else {
	ctest --preset $Preset -C $Configuration -L "^($($Types -join '|'))$"
}
exit $LASTEXITCODE
