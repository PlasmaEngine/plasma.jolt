# Installs local package builds into the sample's Plugins folder and transforms every asset of the sample headlessly.
#
#   powershell -File Samples\VehicleProvingGround\Tools\Cook.ps1 -Sdk <engine checkout> -Cameras <plasma.cameras checkout> -AngelScript <plasma.angelscript checkout> -GameUi <plasma.gameui checkout>
#
# Build the packages first (plasma.jolt: JoltPlugin, EditorPluginJolt, EnginePluginJolt; plasma.cameras: CamerasPlugin,
# EditorPluginCameras; plasma.angelscript: AngelScriptPlugin, EditorPluginAngelScript, EnginePluginAngelScript;
# plasma.gameui: EditorPluginGameUi, EnginePluginGameUi, whose runtime plGameUiPlugin is part of the engine) against the
# same engine build, and close any editor that has the sample open: the transform shares its asset cache.
# The transform runs without a window. Only the processes started here are ended.

param(
  [Parameter(Mandatory = $true)] [string] $Sdk,
  [Parameter(Mandatory = $true)] [string] $Cameras,
  [Parameter(Mandatory = $true)] [string] $AngelScript,
  [Parameter(Mandatory = $true)] [string] $GameUi,
  [string] $Configuration = 'Development',
  [string] $Log = '',
  [int] $TimeoutSeconds = 1800
)

$ErrorActionPreference = 'Stop'

$sample = Split-Path -Parent $PSScriptRoot
$jolt = Split-Path -Parent (Split-Path -Parent $sample)
$bin = "Bin\Windows_x64_$Configuration"
$binaries = Join-Path $Sdk "Binaries\Windows_$Configuration"

if ($Log -eq '') { $Log = Join-Path $sample 'Cook.log' }

# The engine refuses a package whose manifest names another engine build. Local builds are made for the engine in $Sdk,
# so the installed manifests get its ABI tag: platform, compiler, engine version, ABI epoch and configuration.
$engineVersion = (Get-Content (Join-Path $Sdk 'version.txt') -Raw).Trim()
$epoch = ([regex]::Match((Get-Content (Join-Path $Sdk 'Code\Engine\Foundation\Application\Implementation\SdkVersion.cpp') -Raw), '#define PL_SDK_NATIVE_PLUGIN_ABI_EPOCH (\d+)')).Groups[1].Value
$abiConfig = @{ 'Debug' = 'debug'; 'Development' = 'dev'; 'Shipping' = 'rel' }[$Configuration]
$abiTag = "win64-msvc19-$engineVersion-abi$epoch-$abiConfig"

function Install-Package([string] $package, [string] $id, [string] $bundle)
{
  $manifest = Get-Content (Join-Path $package 'Package.plPackage') -Raw
  $version = ([regex]::Match($manifest, '%Version\{"([^"]+)"\}')).Groups[1].Value
  $target = Join-Path $sample "Plugins\$id\$version"

  if (-not (Test-Path (Join-Path $package $bin))) { throw "No $Configuration build of $id in $package\$bin" }

  if (Test-Path $target) { Remove-Item -Recurse -Force $target }
  New-Item -ItemType Directory -Force (Join-Path $target $bin) | Out-Null

  Get-ChildItem (Join-Path $package $bin) -File | Where-Object { $_.Name -like 'pl*' -and $_.Extension -in '.dll', '.pdb' } | Copy-Item -Destination (Join-Path $target $bin)

  # Third-party files the package ships next to its plugins, such as FreeType for the Game UI.
  $dependencies = [regex]::Match($manifest, 'string %PackageDependencies\{([^}]*)\}').Groups[1].Value
  foreach ($file in [regex]::Matches($dependencies, '"([^"]+)"') | ForEach-Object { $_.Groups[1].Value })
  {
    $source = Join-Path (Join-Path $package $bin) $file
    if (-not (Test-Path $source)) { throw "$id lists $file, which is not in $package\$bin" }
    Copy-Item $source (Join-Path $target $bin)
  }

  Copy-Item (Join-Path $package $bundle) $target
  $stamped = $manifest -replace '(string %AbiTag\{)"win64-[^"]*"', ('$1"' + $abiTag + '"')
  [IO.File]::WriteAllText((Join-Path $target 'Package.plPackage'), $stamped, (New-Object Text.UTF8Encoding($false)))

  foreach ($dir in 'Assets', 'Branding', 'EditorIcons', 'Localization')
  {
    if (Test-Path (Join-Path $package $dir)) { Copy-Item (Join-Path $package $dir) (Join-Path $target $dir) -Recurse }
  }

  "Installed $id $version ($abiTag) into $target"
}

Install-Package $jolt 'plasma.jolt' 'Jolt.plPluginBundle'
Install-Package $Cameras 'plasma.cameras' 'Cameras.plPluginBundle'
Install-Package $AngelScript 'plasma.angelscript' 'AngelScript.plPluginBundle'
Install-Package $GameUi 'plasma.gameui' 'GameUi.plPluginBundle'

$freeGb = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB
if ($freeGb -lt 8) { throw ("Only {0:N1} GB of memory is free; not starting a transform." -f $freeGb) }

# A failed assert writes its text and a dump instead of opening a dialog.
$env:PL_SILENT_ASSERTS = '1'

$arguments = @('-project', "`"$sample`"", '-transform', 'Default', '-priority', 'BelowNormal')
$started = Get-Date
$process = Start-Process -FilePath (Join-Path $binaries 'EditorProcessor.exe') -ArgumentList $arguments -WorkingDirectory $binaries -RedirectStandardOutput $Log -RedirectStandardError "$Log.err" -PassThru -WindowStyle Hidden

# Without a handle taken while the process runs, ExitCode stays empty after it ends.
$null = $process.Handle

$failed = $false
try
{
  if (-not $process.WaitForExit($TimeoutSeconds * 1000)) { throw "The transform did not finish within $TimeoutSeconds seconds. See $Log" }
  "EditorProcessor exit code $($process.ExitCode). Log: $Log"

  # The processor can end with 0 while single assets failed: their errors are in the log.
  $failures = Select-String -LiteralPath $Log -Pattern 'Transform all assets failed|Error: Error:' | ForEach-Object { $_.Line.Trim() }
  $failures | ForEach-Object { $_ }
  $failed = $process.ExitCode -ne 0 -or $failures.Count -gt 0
}
finally
{
  if (-not $process.HasExited) { & taskkill /T /F /PID $process.Id | Out-Null }

  # An engine process this run started can outlive its parent. It is found by its parent id and start time.
  Get-CimInstance Win32_Process -Filter "ParentProcessId=$($process.Id)" | Where-Object { $_.CreationDate -ge $started } | ForEach-Object { & taskkill /T /F /PID $_.ProcessId | Out-Null }
}

if ($failed) { exit 1 }
