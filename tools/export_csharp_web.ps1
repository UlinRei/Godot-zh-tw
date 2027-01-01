<#
.SYNOPSIS
    將 Godot 4.8 C# 專案匯出為 Web（實驗功能，詳見 CSharpWebExport.md）。
.DESCRIPTION
    專案會先複製到暫存資料夾，匯出外掛與設定只寫入複本；原專案只會多出輸出資料夾。
.EXAMPLE
    & "G:\Github Repository\Godot-zh-tw\tools\export_csharp_web.ps1" -ProjectPath . -Serve
#>
[CmdletBinding()]
param(
    # 含 project.godot 的資料夾
    [string]$ProjectPath = ".",
    # 輸出資料夾，預設為 <專案>\build\web
    [string]$OutputPath,
    # 匯出 Release（預設 Debug）
    [switch]$Release,
    # 匯出多執行緒版（實驗）；暫存複本與預設輸出資料夾（<專案>\build\web_mt）與單執行緒版分開
    [switch]$Threads,
    # 匯出後啟動本機 HTTP 伺服器（Ctrl+C 結束）
    [switch]$Serve,
    [int]$Port = 8060,
    # 沿用哪個匯出預設的篩選設定；未指定時優先用 Web 預設，其次第一個預設
    [string]$Preset,
    # 先刪除此專案的暫存複本與套件快取（引擎或 GodotSharp 更新後使用）
    [switch]$Clean,

    # 以下為工具鏈路徑，預設值對應本機配置
    [string]$EditorPath,
    [string]$AddonPath,
    [string]$NugetPath,
    [string]$DotnetRoot = (Join-Path $HOME "dotnet11"),
    [string]$EmsdkPath = (Join-Path $HOME "emsdk6"),
    [string]$WorkRoot = (Join-Path ([IO.Path]::GetTempPath()) "godot-csharp-web")
)

$ErrorActionPreference = "Stop"
$utf8 = New-Object Text.UTF8Encoding($false)

$reposRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $EditorPath) { $EditorPath = Join-Path $reposRoot "Godot-web-48\bin\godot.windows.editor.x86_64.mono.console.exe" }
if (-not $AddonPath) { $AddonPath = Join-Path $reposRoot "csweb-lib48\project\addons\DotNetLibGodot" }
if (-not $NugetPath) { $NugetPath = Join-Path $reposRoot "csweb-lib48\.local_nuget" }

function Resolve-FullPath([string]$path) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path).TrimEnd('\')
}

function Invoke-Mirror([string]$source, [string]$target, [string[]]$excludeDirs) {
    $arguments = @($source, $target, "/MIR", "/NFL", "/NDL", "/NJH", "/NJS", "/NP", "/R:1", "/W:1")
    if ($excludeDirs) { $arguments += "/XD"; $arguments += $excludeDirs }
    & robocopy @arguments | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "複製失敗（robocopy $LASTEXITCODE）：$source -> $target" }
}

# 執行外部程式，同時顯示並記錄輸出
function Invoke-Logged([string]$label, [string]$log, [string]$exe, [string[]]$arguments, [switch]$WarnOnly) {
    Write-Host "`n==> $label" -ForegroundColor Cyan
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $exe @arguments 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $log | Out-Host
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previous
    }
    if ($code -ne 0) {
        if (-not $WarnOnly) { throw "$label 失敗（結束代碼 $code），完整輸出：$log" }
        Write-Warning "$label 結束代碼 $code，繼續執行。"
    }
}

# 在 project.godot 的指定區段寫入單行設定值
function Set-GodotSetting([Collections.Generic.List[string]]$lines, [string]$section, [string]$key, [string]$value) {
    $start = $lines.IndexOf("[$section]")
    if ($start -lt 0) {
        $lines.Add(""); $lines.Add("[$section]"); $lines.Add(""); $lines.Add("$key=$value")
        return
    }
    for ($i = $start + 1; $i -lt $lines.Count -and -not $lines[$i].StartsWith("["); $i++) {
        if ($lines[$i].StartsWith("$key=")) { $lines[$i] = "$key=$value"; return }
    }
    $lines.Insert($start + 1, "$key=$value")
}

# ---- 檢查輸入 ----
$ProjectPath = Resolve-FullPath $ProjectPath
if (-not $OutputPath) { $OutputPath = Join-Path $ProjectPath $(if ($Threads) { "build\web_mt" } else { "build\web" }) }
$OutputPath = Resolve-FullPath $OutputPath

$projectFile = Join-Path $ProjectPath "project.godot"
if (-not (Test-Path -LiteralPath $projectFile)) { throw "找不到 project.godot：$ProjectPath" }
if ($OutputPath -eq $ProjectPath) { throw "輸出資料夾不可以是專案根目錄。" }

$required = @{
    "Web 匯出用編輯器" = $EditorPath
    "匯出外掛"         = $AddonPath
    "本機 nupkg"       = $NugetPath
    ".NET SDK"         = (Join-Path $DotnetRoot "dotnet.exe")
    "Emscripten"       = (Join-Path $EmsdkPath "emsdk_env.ps1")
}
foreach ($item in $required.GetEnumerator()) {
    if (-not (Test-Path -LiteralPath $item.Value)) { throw "找不到$($item.Key)：$($item.Value)" }
}

$projectText = [IO.File]::ReadAllText($projectFile)
$assemblyName = [regex]::Match($projectText, '(?m)^project/assembly_name="([^"]+)"').Groups[1].Value
$csprojFiles = @(Get-ChildItem -LiteralPath $ProjectPath -Filter *.csproj -File)
if ($csprojFiles.Count -eq 0) { throw "專案根目錄沒有 .csproj，這不是 C# 專案。" }
if (-not $assemblyName) {
    if ($csprojFiles.Count -ne 1) { throw "有多個 .csproj 且 project.godot 未指定 dotnet/project/assembly_name。" }
    $assemblyName = $csprojFiles[0].BaseName
}
if (-not ($csprojFiles.BaseName -contains $assemblyName)) { throw "找不到 $assemblyName.csproj。" }

# ---- 建立暫存複本 ----
$md5 = [Security.Cryptography.MD5]::Create()
$hash = -join ($md5.ComputeHash($utf8.GetBytes($ProjectPath.ToLowerInvariant()))[0..3] | ForEach-Object { $_.ToString("x2") })
$variant = if ($Threads) { "" } else { "_nothreads" }
$mode = if ($Release) { "release" } else { "debug" }
foreach ($kind in "debug", "release") {
    $library = Join-Path $AddonPath "platform\web\template_$kind$variant\libgodot.a"
    if ($kind -eq $mode -and -not (Test-Path -LiteralPath $library)) { throw "找不到 Godot 靜態函式庫：$library" }
}
$workDir = Join-Path $WorkRoot "$assemblyName-$hash$(if ($Threads) { '-mt' })"
$workProject = Join-Path $workDir "project"
$packages = Join-Path $workDir "packages"

# 引擎函式庫或 GodotSharp 套件有變動時，舊的建置快取會讓更新失效，需整個重建
$toolchain = @(
    @(
        Get-ChildItem (Join-Path $AddonPath "platform\web\template_debug$variant\libgodot.a"), (Join-Path $AddonPath "platform\web\template_release$variant\libgodot.a"), (Join-Path $NugetPath "*.nupkg")
        # 啟動腳本與 JS 函式庫變動時，增量建置不會重新連結
        Get-ChildItem (Join-Path $AddonPath "platform\web\default"), (Join-Path $AddonPath "bootstrap") -Recurse -File
    ) | Sort-Object FullName | ForEach-Object { "$($_.FullName)|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)" }
) -join "`n"
$stamp = Join-Path $workDir "toolchain.txt"
if ((Test-Path -LiteralPath $workDir) -and -not $Clean) {
    if (-not (Test-Path -LiteralPath $stamp) -or [IO.File]::ReadAllText($stamp) -ne $toolchain) {
        Write-Host "==> 工具鏈已變動，清除舊的暫存複本" -ForegroundColor Yellow
        $Clean = $true
    }
}
if ($Clean -and (Test-Path -LiteralPath $workDir)) { Remove-Item -LiteralPath $workDir -Recurse -Force }
New-Item -ItemType Directory -Force $workProject, $OutputPath | Out-Null
[IO.File]::WriteAllText($stamp, $toolchain, $utf8)

# 輸出資料夾在專案內時，避免原專案的編輯器匯入輸出檔
if ($OutputPath.StartsWith("$ProjectPath\", [StringComparison]::OrdinalIgnoreCase)) {
    $ignore = Join-Path $OutputPath ".gdignore"
    if (-not (Test-Path -LiteralPath $ignore)) { New-Item -ItemType File $ignore | Out-Null }
}

Write-Host "==> 複製專案到 $workProject" -ForegroundColor Cyan
$excluded = @($OutputPath)
foreach ($name in ".godot", ".git", ".vs", ".idea", "bin", "obj") {
    $excluded += Join-Path $ProjectPath $name
    $excluded += Join-Path $workProject $name
}
Invoke-Mirror $ProjectPath $workProject $excluded

# 缺少方案檔時 Godot 只會逐檔印出錯誤、仍回傳成功，需事先擋下。
# 在複本中檢查，solution_directory 指到專案外時才抓得到。
$solutionSetting = [regex]::Match($projectText, '(?m)^project/solution_directory="([^"]*)"').Groups[1].Value -replace '^res://', ''
$solutionDir = [IO.Path]::GetFullPath([IO.Path]::Combine($workProject, $solutionSetting))
$workCsproj = Join-Path $workProject "$assemblyName.csproj"
$hasSolution = Test-Path -LiteralPath (Join-Path $solutionDir "$assemblyName.sln")
if (-not $hasSolution -and (Test-Path -LiteralPath $solutionDir)) {
    foreach ($solution in Get-ChildItem -LiteralPath $solutionDir -File | Where-Object { $_.Extension -in ".sln", ".slnx" }) {
        foreach ($match in [regex]::Matches([IO.File]::ReadAllText($solution.FullName), '"([^"]+\.csproj)"')) {
            if ([IO.Path]::GetFullPath([IO.Path]::Combine($solutionDir, $match.Groups[1].Value)) -eq $workCsproj) { $hasSolution = $true }
        }
    }
}
if (-not $hasSolution) {
    $expected = [IO.Path]::GetFullPath([IO.Path]::Combine($ProjectPath, $solutionSetting))
    throw ("找不到包含 $assemblyName.csproj 的方案檔（.sln 或 .slnx）：$expected`n" +
        "請在 Godot 編輯器以「專案 > 工具 > C#」建立 C# solution，或執行：`n" +
        "  dotnet new sln --format sln -n $assemblyName -o `"$expected`"`n" +
        "  dotnet sln `"$(Join-Path $expected "$assemblyName.sln")`" add `"$(Join-Path $ProjectPath "$assemblyName.csproj")`"")
}

$workAddon = Join-Path $workProject "addons\DotNetLibGodot"
Invoke-Mirror $AddonPath $workAddon @((Join-Path $AddonPath "template"), (Join-Path $workAddon "template"))
New-Item -ItemType Directory -Force (Join-Path $workAddon "template") | Out-Null
Copy-Item (Join-Path $AddonPath "platform\web\template_release$variant\godot.web.zip") (Join-Path $workAddon "template\godot.web.zip") -Force

# Web 匯出未啟用 GDExtension 支援，從複本移除，避免啟動時出現載入錯誤
$extensions = @(Get-ChildItem -LiteralPath $workProject -Recurse -File -Filter *.gdextension)
foreach ($extension in $extensions) {
    Write-Warning "Web 版不載入 GDExtension，已從複本排除：$($extension.FullName.Substring($workProject.Length + 1))"
    Remove-Item -LiteralPath $extension.FullName -Force
}
$extensionList = Join-Path $workProject ".godot\extension_list.cfg"
if (Test-Path -LiteralPath $extensionList) { Remove-Item -LiteralPath $extensionList -Force }

# ---- 調整複本的 .csproj ----
$csprojPath = Join-Path $workProject "$assemblyName.csproj"
[xml]$csproj = [IO.File]::ReadAllText($csprojPath)
$root = $csproj.DocumentElement
$ns = $root.NamespaceURI

if ($root.OuterXml -match 'ProjectReference Include="\.\.') {
    Write-Warning "偵測到指向專案資料夾外的 ProjectReference，複本中會找不到該專案。"
}

$root.SetAttribute("Sdk", "Godot.NET.Sdk/4.8.0")
foreach ($node in @($csproj.SelectNodes("//*[local-name()='TargetFramework']"))) { $node.InnerText = "net11.0" }

$properties = $csproj.CreateElement("PropertyGroup", $ns)
$values = [ordered]@{
    TargetFramework     = "net11.0"
    LangVersion         = "latest"
    AllowUnsafeBlocks   = "true"
    EnableDynamicLoading = "true"
    WasmEnableThreads   = "$($Threads.IsPresent)".ToLowerInvariant()
}
foreach ($pair in $values.GetEnumerator()) {
    $element = $csproj.CreateElement($pair.Key, $ns)
    $element.InnerText = $pair.Value
    [void]$properties.AppendChild($element)
}
# Web 發佈會修剪組件，.NET 因此預設停用 System.Text.Json 反射序列化；專案未自行指定時啟用
$element = $csproj.CreateElement("JsonSerializerIsReflectionEnabledByDefault", $ns)
$element.SetAttribute("Condition", "'`$(JsonSerializerIsReflectionEnabledByDefault)' == ''")
$element.InnerText = "true"
[void]$properties.AppendChild($element)
[void]$root.AppendChild($properties)

if ($root.OuterXml -notmatch 'LibGodot\.props') {
    $import = $csproj.CreateElement("Import", $ns)
    $import.SetAttribute("Project", "addons/DotNetLibGodot/LibGodot.props")
    [void]$root.PrependChild($import)
    $import = $csproj.CreateElement("Import", $ns)
    $import.SetAttribute("Project", "addons/DotNetLibGodot/LibGodot.targets")
    [void]$root.AppendChild($import)
}
$csproj.Save($csprojPath)

# ---- NuGet 與 SDK 設定 ----
# Godot 套件只取本機修改版，並使用獨立快取，避免污染全域 NuGet 快取
$nugetConfig = @"
<?xml version="1.0" encoding="utf-8"?>
<configuration>
  <config>
    <add key="globalPackagesFolder" value="$([Security.SecurityElement]::Escape($packages))" />
  </config>
  <packageSources>
    <clear />
    <add key="godot-web" value="$([Security.SecurityElement]::Escape($NugetPath))" />
    <add key="nuget.org" value="https://api.nuget.org/v3/index.json" />
  </packageSources>
  <packageSourceMapping>
    <clear />
    <packageSource key="godot-web">
      <package pattern="Godot.NET.Sdk" />
      <package pattern="Godot.SourceGenerators" />
      <package pattern="GodotSharp" />
      <package pattern="GodotSharpEditor" />
    </packageSource>
    <packageSource key="nuget.org">
      <package pattern="*" />
    </packageSource>
  </packageSourceMapping>
</configuration>
"@
Get-ChildItem -LiteralPath $workProject -File | Where-Object { $_.Name -ieq "nuget.config" } | Remove-Item -Force
[IO.File]::WriteAllText((Join-Path $workProject "nuget.config"), $nugetConfig, $utf8)

$sdkVersion = Get-ChildItem (Join-Path $DotnetRoot "sdk") -Directory | Where-Object Name -like "11.*" | Sort-Object Name | Select-Object -Last 1
if (-not $sdkVersion) { throw "$DotnetRoot 內沒有 .NET 11 SDK。" }
[IO.File]::WriteAllText((Join-Path $workProject "global.json"),
    "{`"sdk`":{`"version`":`"$($sdkVersion.Name)`",`"rollForward`":`"latestMajor`",`"allowPrerelease`":true}}", $utf8)

# ---- project.godot 與匯出預設 ----
$lines = [Collections.Generic.List[string]]([IO.File]::ReadAllLines((Join-Path $workProject "project.godot")))
Set-GodotSetting $lines "dotnet" "project/assembly_name" "`"$assemblyName`""
Set-GodotSetting $lines "dotnet" "project/ignore_not_supported_export_error" "true"
$plugin = '"res://addons/DotNetLibGodot/plugin.cfg"'
$enabled = $lines | Where-Object { $_.StartsWith("enabled=PackedStringArray(") } | Select-Object -First 1
if (-not $enabled) {
    Set-GodotSetting $lines "editor_plugins" "enabled" "PackedStringArray($plugin)"
} elseif (-not $enabled.Contains($plugin)) {
    $inner = $enabled.Substring("enabled=PackedStringArray(".Length).TrimEnd(')')
    $list = (@($inner, $plugin) | Where-Object { $_ }) -join ", "
    Set-GodotSetting $lines "editor_plugins" "enabled" "PackedStringArray($list)"
}
[IO.File]::WriteAllLines((Join-Path $workProject "project.godot"), $lines, $utf8)

# 沿用原專案匯出預設的檔案篩選條件
$settings = [ordered]@{
    export_filter   = '"all_resources"'
    include_filter  = '""'
    exclude_filter  = '""'
    custom_features = '""'
}
$presetPath = Join-Path $ProjectPath "export_presets.cfg"
$blocks = @()
if (Test-Path -LiteralPath $presetPath) {
    $blocks = @([regex]::Split([IO.File]::ReadAllText($presetPath), '(?m)^(?=\[preset\.\d+\]\s*$)') |
        Where-Object { $_ -match '^\[preset\.\d+\]' } |
        ForEach-Object { [regex]::Split($_, '(?m)^\[preset\.\d+\.options\]')[0] })
}
if ($Preset) {
    $source = $blocks | Where-Object { $_ -match "(?m)^name=`"$([regex]::Escape($Preset))`"\s*$" } | Select-Object -First 1
    if (-not $source) { throw "export_presets.cfg 內找不到匯出預設：$Preset" }
} else {
    $source = $blocks | Where-Object { $_ -match '(?m)^platform="Web"' } | Select-Object -First 1
    if (-not $source -and $blocks.Count) { $source = $blocks[0] }
}
if ($source) {
    Write-Host "==> 沿用匯出預設「$([regex]::Match($source, '(?m)^name="([^"]*)"').Groups[1].Value)」的篩選設定" -ForegroundColor Cyan
    foreach ($key in @($settings.Keys) + "export_files") {
        $match = [regex]::Match($source, "(?m)^$key=(.*?)\r?$")
        if ($match.Success) { $settings[$key] = $match.Groups[1].Value }
    }
    if ($settings.export_filter -eq '"customized"') {
        Write-Warning "不支援 customized 匯出模式，改為匯出全部資源。"
        $settings.export_filter = '"all_resources"'
    }
}
$filterLines = ($settings.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" }) -join "`n"
$preset = @"
[preset.0]

name="Web"
platform="Web"
runnable=true
$filterLines
export_path=""
script_export_mode=2

[preset.0.options]

custom_template/debug="addons/DotNetLibGodot/template/godot.web.zip"
custom_template/release="addons/DotNetLibGodot/template/godot.web.zip"
variant/extensions_support=false
variant/thread_support=$("$($Threads.IsPresent)".ToLowerInvariant())
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=true
html/canvas_resize_policy=2
html/focus_canvas_on_start=true
dotnet/include_scripts_content=false
dotnet/include_debug_symbols=false
dotnet/embed_build_outputs=false
dotnet_libgodot/export_libgodot=true
dotnet_libgodot/include_debug_symbols=0
dotnet_libgodot/libgodot_library_type=0
"@
[IO.File]::WriteAllText((Join-Path $workProject "export_presets.cfg"), $preset, $utf8)

# ---- 建置與匯出 ----
$savedEnvironment = @{}
Get-ChildItem Env: | ForEach-Object { $savedEnvironment[$_.Name] = $_.Value }
$savedEncoding = [Console]::OutputEncoding
$watch = [Diagnostics.Stopwatch]::StartNew()
try {
    [Console]::OutputEncoding = $utf8
    # emsdk_env 會把一般訊息寫到 stderr，暫時不視為錯誤
    $ErrorActionPreference = "Continue"
    . (Join-Path $EmsdkPath "emsdk_env.ps1") *> $null
    $ErrorActionPreference = "Stop"
    $env:DOTNET_ROOT = $DotnetRoot
    $env:PATH = "$DotnetRoot;$env:PATH"

    Invoke-Logged "建置 C# 專案" (Join-Path $workDir "build.log") (Join-Path $DotnetRoot "dotnet.exe") @("build", $csprojPath, "-c", "Debug", "-nologo")
    # 4.8 的 --import 可能在收尾時當掉（匯入已完成），成敗由後面的匯出判定
    Invoke-Logged "匯入資源" (Join-Path $workDir "import.log") $EditorPath @("--headless", "--path", $workProject, "--import") -WarnOnly

    $exportMode = if ($Release) { "--export-release" } else { "--export-debug" }
    $html = Join-Path $OutputPath "index.html"
    $exportLog = Join-Path $workDir "export.log"
    $started = Get-Date
    Write-Host "`n首次匯出可能超過 10 分鐘。" -ForegroundColor Yellow
    Invoke-Logged "匯出 Web" $exportLog $EditorPath @("--headless", "--path", $workProject, $exportMode, "Web", $html)

    # Godot 即使發佈失敗也可能回傳 0，需另外檢查
    $wasm = Join-Path $OutputPath "index.wasm"
    if ((Select-String -LiteralPath $exportLog -SimpleMatch "DotNetLibGodot: dotnet publish failed" -Quiet) -or
        -not (Test-Path -LiteralPath $wasm) -or (Get-Item -LiteralPath $wasm).LastWriteTime -lt $started) {
        throw "匯出失敗，完整輸出：$exportLog"
    }
} finally {
    [Console]::OutputEncoding = $savedEncoding
    Get-ChildItem Env: | Where-Object { -not $savedEnvironment.ContainsKey($_.Name) } | ForEach-Object { Remove-Item "Env:$($_.Name)" }
    foreach ($pair in $savedEnvironment.GetEnumerator()) { Set-Item "Env:$($pair.Key)" $pair.Value }
}

Write-Host ("`n匯出完成（{0:mm\:ss}）：{1}" -f $watch.Elapsed, $OutputPath) -ForegroundColor Green

$server = Join-Path $PSScriptRoot "serve_web.py"
if ($Serve) {
    Write-Host "Ctrl+C 結束伺服器" -ForegroundColor Green
    & python $server $OutputPath --port $Port
} else {
    Write-Host "試玩：python `"$server`" `"$OutputPath`" --port $Port"
}
