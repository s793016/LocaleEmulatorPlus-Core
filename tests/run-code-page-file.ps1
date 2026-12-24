param(
    [string]$VcTools = 'D:\VisualStudio2026\VC\Tools\MSVC\14.44.35207',
    [string]$SdkRoot = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$SdkVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputRoot = Join-Path $repoRoot 'out'
. "$PSScriptRoot\standard-modules.ps1"
$runtimeRoot = Join-Path $outputRoot 'code-page-file-test-runtime'
New-Item -ItemType Directory -Path $runtimeRoot -Force | Out-Null
foreach ($arch in @('x86','x64')) {
    $compiler = "$VcTools\bin\Hostx64\$arch\cl.exe"
    $env:LIB = "$VcTools\lib\$arch;$SdkRoot\Lib\$SdkVersion\ucrt\$arch;$SdkRoot\Lib\$SdkVersion\um\$arch"
    $includes = @("/I$VcTools\include", "/I$SdkRoot\Include\$SdkVersion\ucrt", "/I$SdkRoot\Include\$SdkVersion\shared", "/I$SdkRoot\Include\$SdkVersion\um")
    $standard = Build-StandardModules -Compiler $compiler -VcTools $VcTools -Includes $includes -OutputDirectory "$outputRoot\code-page-file-std-$arch"
    $references = $standard.References
    $language = $standard.Language
    $ifc = "$outputRoot\code-page-file-$arch.ifc"
    $moduleObject = "$outputRoot\code-page-file-module-$arch.obj"
    & $compiler /nologo /utf-8 /c $language /EHsc /MT $includes $references /interface "$repoRoot\include\LocaleEmulatorPlus.ixx" "/ifcOutput$ifc" "/Fo$moduleObject"
    if ($LASTEXITCODE -ne 0) { throw "Module compile failed: $arch" }
    $moduleObjects = @($moduleObject) + $standard.Objects
    & $compiler /nologo /utf-8 $language /EHsc /MT $includes $references /reference "LocaleEmulatorPlus=$ifc" "$PSScriptRoot\code-page-file-probe.cpp" $moduleObjects user32.lib "/Fo$outputRoot\code-page-file-probe-$arch.obj" "/Fe$outputRoot\code-page-file-probe-$arch.exe"
    if ($LASTEXITCODE -ne 0) { throw "Code page file probe compile failed: $arch" }
    foreach ($name in @("LoaderDll_$arch.dll", "LocaleEmulatorPlus_$arch.dll")) {
        Copy-Item -LiteralPath "$outputRoot\$arch\$name" -Destination (Join-Path $runtimeRoot $name) -Force
    }
}
$cases = @('custom','nested','forward-slash','japanese','oem-differs','none','v4',
    'missing','relative','device','directory','unterminated','wrong-page','truncated','not-nls')
foreach ($arch in @('x86','x64')) {
    $other = if ($arch -eq 'x86') { 'x64' } else { 'x86' }
    foreach ($case in $cases) {
        & "$outputRoot\code-page-file-probe-$arch.exe" "$runtimeRoot\LoaderDll_$arch.dll" $case
        if ($LASTEXITCODE -ne 0) { throw "Code page file probe failed: $arch/$case exit=$LASTEXITCODE" }
    }
    & "$outputRoot\code-page-file-probe-$arch.exe" "$runtimeRoot\LoaderDll_$arch.dll" nested "$outputRoot\code-page-file-probe-$other.exe"
    if ($LASTEXITCODE -ne 0) { throw "Code page file cross-architecture probe failed: $arch->$other exit=$LASTEXITCODE" }
}
Write-Output 'Code page file probes passed (32 cases).'
