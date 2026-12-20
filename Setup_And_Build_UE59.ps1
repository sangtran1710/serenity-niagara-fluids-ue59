param(
    [string]$UE59Root = $env:UE59_ROOT,
    [string]$VFXForgeSuiteRoot = $env:VFXFORGE_SUITE_ROOT,
    [switch]$SkipPluginBuild,
    [switch]$NoLaunchEditor
)

$ErrorActionPreference = "Stop"
$HandoffRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$UProject = Join-Path $HandoffRoot "SerenityFlowUE59\SerenityFlowUE59.uproject"
$PluginFile = Join-Path $HandoffRoot "SerenityFlowUE59\Plugins\VFXForge\VFXForge.uplugin"

function Find-UE59Root {
    param([string]$Hint)
    $candidates = @()
    if ($Hint) { $candidates += $Hint }
    $candidates += @(
        (Join-Path ${env:ProgramFiles} "Epic Games\UE_5.9"),
        (Join-Path ${env:USERPROFILE} "Epic Games\UE_5.9")
    )
    # Check Epic Games LauncherInstalled.dat
    $dat = Join-Path ${env:ProgramData} "Epic\UnrealEngineLauncher\LauncherInstalled.dat"
    if (Test-Path $dat) {
        try {
            $json = Get-Content $dat -Raw | ConvertFrom-Json
            foreach ($app in $json.InstallationList) {
                if ($app.AppName -eq "UE_5.9" -and $app.InstallLocation) {
                    $candidates = @($app.InstallLocation) + $candidates
                }
            }
        } catch {}
    }
    # Check Windows Registry custom builds / installs (Note: Epic uses "Epic Games" with space for Builds)
    if (Test-Path "HKCU:\Software\Epic Games\Unreal Engine\Builds") {
        try {
            $builds = Get-ItemProperty "HKCU:\Software\Epic Games\Unreal Engine\Builds"
            if ($builds.'5.9') { $candidates = @($builds.'5.9') + $candidates }
            foreach ($prop in $builds.PSObject.Properties) {
                if ($prop.Name -notlike "PS*" -and $prop.Value -is [string]) {
                    $verFile = Join-Path $prop.Value "Engine\Build\Build.version"
                    if (Test-Path $verFile) {
                        $verJson = Get-Content $verFile -Raw | ConvertFrom-Json
                        if ($verJson.MajorVersion -eq 5 -and $verJson.MinorVersion -eq 9) {
                            $candidates += $prop.Value
                        }
                    }
                }
            }
        } catch {}
    }
    foreach ($regPath in @("HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9", "HKLM:\SOFTWARE\Epic Games\Unreal Engine\5.9", "HKCU:\SOFTWARE\EpicGames\Unreal Engine")) {
        if (Test-Path $regPath) {
            try {
                $props = Get-ItemProperty $regPath
                if ($props.InstalledDirectory) { $candidates += $props.InstalledDirectory }
            } catch {}
        }
    }
    # Scan top-level and 1-level-deep folders on local fixed drives for UE_5.9
    foreach ($drv in (Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Root -match '^[A-Z]:\\$' })) {
        $candidates += (Join-Path $drv.Root "UE_5.9")
        $candidates += (Join-Path $drv.Root "Epic Games\UE_5.9")
        try {
            Get-ChildItem $drv.Root -Directory -ErrorAction SilentlyContinue | ForEach-Object {
                $sub = Join-Path $_.FullName "UE_5.9"
                if (Test-Path (Join-Path $sub "Engine\Binaries\Win64\UnrealEditor.exe")) {
                    $candidates += $sub
                }
            }
        } catch {}
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c "Engine\Binaries\Win64\UnrealEditor.exe"))) {
            return $c
        }
    }
    throw "Could not auto-detect UE 5.9 installation! Pass -UE59Root 'C:\Path\To\UE_5.9' or set `$env:UE59_ROOT."
}

$ResolvedUE = Find-UE59Root -Hint $UE59Root
$env:UE59_ROOT = $ResolvedUE

# Give the Editor Knowledge gateway a portable playbook root when the suite is
# checked out beside the project. The repository path is derived from this
# script location, so no drive letter is baked into the setup workflow.
if (-not $VFXForgeSuiteRoot) {
    $workspaceParent = Split-Path (Split-Path $HandoffRoot -Parent) -Parent
    $siblingSuite = Join-Path $workspaceParent "VFXForge-Suite"
    if (Test-Path (Join-Path $siblingSuite "playbook")) {
        $VFXForgeSuiteRoot = $siblingSuite
    }
}
if ($VFXForgeSuiteRoot -and (Test-Path (Join-Path $VFXForgeSuiteRoot "playbook"))) {
    $env:VFXFORGE_SUITE_ROOT = (Resolve-Path $VFXForgeSuiteRoot).Path
    Write-Host "[setup] VFXForge playbook root: $env:VFXFORGE_SUITE_ROOT" -ForegroundColor Cyan
} else {
    Write-Warning "VFXFORGE_SUITE_ROOT was not found. Knowledge search may report zero indexed documents. Pass -VFXForgeSuiteRoot or set the environment variable."
}

$UEExe = Join-Path $ResolvedUE "Engine\Binaries\Win64\UnrealEditor.exe"
$RunUAT = Join-Path $ResolvedUE "Engine\Build\BatchFiles\RunUAT.bat"
Write-Host "[1/3] Found Unreal Engine 5.9 at: $ResolvedUE" -ForegroundColor Cyan

# Ensure VFXForge binary exists for UE 5.9 (or build it cleanly via RunUAT BuildPlugin / UBT)
$PluginDll = Join-Path $HandoffRoot "SerenityFlowUE59\Plugins\VFXForge\Binaries\Win64\UnrealEditor-VFXForge.dll"
if ((-not $SkipPluginBuild) -and (Test-Path $PluginFile) -and (-not (Test-Path $PluginDll))) {
    Write-Host "[2/3] Compiling VFXForge v1.3 Editor MCP Plugin for UE 5.9 (via UBT -NoUBA, sandbox-safe)..." -ForegroundColor Yellow
    $DotnetExe = Join-Path $ResolvedUE "Engine\Binaries\ThirdParty\DotNet\8.0.412\win-x64\dotnet.exe"
    if (-not (Test-Path $DotnetExe)) {
        $DotnetFound = Get-ChildItem (Join-Path $ResolvedUE "Engine\Binaries\ThirdParty\DotNet") -Recurse -Filter "dotnet.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($DotnetFound) { $DotnetExe = $DotnetFound.FullName }
    }
    $UBTDll = Join-Path $ResolvedUE "Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.dll"
    if ((Test-Path $DotnetExe) -and (Test-Path $UBTDll)) {
        & $DotnetExe $UBTDll UnrealEditor Win64 Development "-Project=$UProject" -NoUBA -WaitMutex
    } else {
        $TmpPkg = Join-Path $HandoffRoot "_tmp_vfxforge_ue59_build"
        if (Test-Path $TmpPkg) { Remove-Item -Recurse -Force $TmpPkg }
        & $RunUAT BuildPlugin -Plugin="$PluginFile" -Package="$TmpPkg" -TargetPlatforms=Win64 -Rocket -NoUBA
        if ($LASTEXITCODE -eq 0 -and (Test-Path (Join-Path $TmpPkg "Binaries\Win64"))) {
            $DestBin = Join-Path $HandoffRoot "SerenityFlowUE59\Plugins\VFXForge\Binaries"
            if (Test-Path $DestBin) { Remove-Item -Recurse -Force $DestBin }
            Copy-Item -Recurse -Force (Join-Path $TmpPkg "Binaries") $DestBin
            Remove-Item -Recurse -Force $TmpPkg -ErrorAction SilentlyContinue
        }
    }
    if ($LASTEXITCODE -eq 0 -and (Test-Path $PluginDll)) {
        Write-Host "      VFXForge v1.3 (UE 5.9) compiled successfully!" -ForegroundColor Green
    } else {
        Write-Warning "VFXForge C++ compile failed or Visual Studio C++ toolchain not installed. Disabling VFXForge in .uproject so UE 5.9 opens cleanly with stock PythonScriptPlugin."
        $upObj = Get-Content $UProject -Raw | ConvertFrom-Json
        foreach ($pl in $upObj.Plugins) {
            if ($pl.Name -eq "VFXForge") { $pl.Enabled = $false }
        }
        # Enable stock PythonScriptPlugin for headless/commandline automation fallback
        if (-not ($upObj.Plugins | Where-Object { $_.Name -eq "PythonScriptPlugin" })) {
            $upObj.Plugins += [PSCustomObject]@{ Name = "PythonScriptPlugin"; Enabled = $true; TargetAllowList = @("Editor") }
        }
        $upObj | ConvertTo-Json -Depth 6 | Set-Content -Path $UProject -Encoding UTF8
    }
} else {
    Write-Host "[2/3] VFXForge plugin check complete." -ForegroundColor Green
}

if (-not $NoLaunchEditor) {
    Write-Host "[3/3] Launching UE 5.9 Editor on /Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25..." -ForegroundColor Cyan
    Start-Process -FilePath $UEExe -ArgumentList @(
        "`"$UProject`"",
        "/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25",
        "-nop4",
        "-nosplash"
    )
    Write-Host "Done! Wait ~20-30s for UE 5.9 Editor (& MCP port 19090 if VFXForge enabled) to come online." -ForegroundColor Green
}

