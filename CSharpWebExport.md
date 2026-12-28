# C# Web 匯出（實驗，Godot 4.8）

本文件記錄以 LibGodot 方式匯出 C# 專案到 Web 的實驗流程。此功能尚未併入 `main`，也不屬於已採用的自訂功能；上游相關 PR 仍為 draft／open，不得對上游發表任何內容。

## 原理

上游 PR #123930 把 Godot 靜態連結成 LibGodot 函式庫，再由一般的 C# `browser-wasm` `dotnet publish` 流程連結成單一 wasm。專案端靠 `NoctemCat/GodotPRDemos`（分支 `libgodot_mono_web_minimal`，MIT）的 `DotNetLibGodot` 外掛匯出。

## 引擎端

- 分支：`upgrade/4.8-csharp-web`（本機，worktree 為 `Godot-web-48`），目前提交 `6d42eb04f7`，基於 `upgrade/4.8` 的 `cd43399771`。
- 差異備份：`patches/engine-csharp-web-4.8.patch`（`git diff cd43399771 6d42eb04f7`）。
- 內容：套用上游 PR #123842、#123251、#123311、#121502、#123911、#123930，手動解決與 4.8 的衝突（`platform/web/SCsub`、`detect.py`、`web_libgodot.cpp`、`export_plugin.cpp`、`gd_mono.cpp`、`csharp_script.cpp`）。#123922 未套用。
- 額外修正：`godotsharp_initialize_marshaling_information` 的輸出參數由 `size_t*` 改為 `uint64_t*`（wasm32 上 `size_t` 為 32 位元，C# 端以 `ulong` 讀取）。
- 沒有 RenderingDevice 時仍註冊 `RenderingServer.get_rendering_device` 與 `create_local_rendering_device` 並回傳 null；否則 C# 的 `RenderingServer` 整個類別初始化失敗。
- 4.7.2 曾遇到的 `function signature mismatch`（`Error` 為 `long`，原生回傳 `int32_t`）在 4.8-stable 已由上游修正。

## 工具鏈（裝置 B）

- .NET SDK `11.0.100-rc.3`（`C:\Users\ASUS\dotnet11`），含 `wasm-tools` workload；每次命令需設定 `DOTNET_ROOT` 與 `PATH`。
- Emscripten 6.0.2（`C:\Users\ASUS\emsdk6`），以 `emsdk_env.ps1` 啟用；既有 emsdk 4.0.11 與其他 .NET 不受影響。

## 建置步驟

```powershell
# 1. Web 範本（靜態函式庫）
scons platform=web target=template_release library_type=static_library module_mono_enabled=yes lto=none threads=no disable_exceptions=yes ccflags="-sWASM_LEGACY_EXCEPTIONS=0" linkflags="-sWASM_LEGACY_EXCEPTIONS=0" -j12

# 2. Windows Mono editor（供產生 glue 與 nupkg）
scons platform=windows target=editor arch=x86_64 module_mono_enabled=yes dev_build=no accesskit=no d3d12=no -j12
.\bin\godot.windows.editor.x86_64.mono.console.exe --headless --generate-mono-glue modules/mono/glue
python modules/mono/build_scripts/build_assemblies.py --godot-output-dir ./bin --push-nupkgs-local <本機 nuget 目錄>
```

產物 `bin/libgodot.web.template_release.wasm32.nothreads.a` 與 `bin/godot.web.template_release.wasm32.nothreads.mono.zip`，分別複製到外掛 `platform/web/template_{release,debug}_nothreads/`（`libgodot.a`、`godot.web.zip`）。

## 專案端（外掛修補）

`patches/dotnet-libgodot-addon-web.patch` 以 GodotPRDemos 提交 `8aa8b99d6e` 為基準，修補：

- `LibGodotSubstitute.cs`：`NativeFuncs.Initialize` 之後補 `Marshaling.Initialize();`。4.8 的 GodotSharp 需要它，缺少時字串偏移量錯誤，腳本路徑變空字串，所有 C# 腳本都報 `Cannot instantiate C# script`。
- `LibGodotPlatform.targets`：static 時加 `<NativeFileReference Include="$(LibGodotDirPath)libgodot.a" />`（web SDK 忽略 `NativeLibrary`，否則 `libgodot` 沒連入）。
- `DotNetLibGodotExport.cs`：子處理程序重新導向 stdout／stderr（.NET 11 RC3 會報 `StandardOutputEncoding`），並移除 `MSBUILD*`、`DOTNET_MSBUILD*`、`DOTNET_HOST*` 環境變數（否則找不到 `Microsoft.NET.Sdk.WebAssembly`）。
- 另需把引擎 `platform/web/js/libs/` 複製到外掛 `platform/web/default/libs/`（移除 `audio*.worklet.js`、`*.externs.js` 與編輯器除錯相關檔），`patch_em_gl.js` 複製到 `default/post/`。

專案 csproj 使用 `Godot.NET.Sdk/4.8.0` 與本機 nuget 來源，`WasmEnableThreads=false`。

## 一鍵匯出腳本

`tools/export_csharp_web.ps1` 可從任何 C# 專案資料夾呼叫：

```powershell
& "G:\Github Repository\Godot-zh-tw\tools\export_csharp_web.ps1" -ProjectPath . -Serve
```

| 參數 | 說明 | 預設值 |
| --- | --- | --- |
| `-ProjectPath` | 含 `project.godot` 的資料夾 | 目前資料夾 |
| `-OutputPath` | 輸出資料夾 | `<專案>\build\web` |
| `-Release` | 匯出 Release | 關閉（Debug） |
| `-Serve`、`-Port` | 匯出後啟動本機 HTTP 伺服器 | 連接埠 `8060` |
| `-Preset` | 沿用哪個匯出預設的篩選、資源清單與自訂 feature | Web 預設，其次第一個預設 |
| `-Clean` | 刪除暫存複本與套件快取；函式庫或 nupkg 變動時會自動執行 | 關閉 |
| `-EditorPath`、`-AddonPath`、`-NugetPath`、`-DotnetRoot`、`-EmsdkPath`、`-WorkRoot` | 工具鏈與暫存路徑 | 本文件記載的裝置 B 配置 |

腳本把專案複製到 `%TEMP%\godot-csharp-web`，外掛、`.csproj`（改為 `net11.0`）、`nuget.config`、`global.json` 與匯出預設只寫入複本。原專案只會多出輸出資料夾；輸出在專案內時會附上 `.gdignore`。指向專案資料夾外的 `ProjectReference` 不支援。

複本另外會做兩項調整：啟用 `JsonSerializerIsReflectionEnabledByDefault`（專案自行指定時以專案為準），並移除所有 `.gdextension`（Web 版未啟用 GDExtension）。

Web 版不存在的類別（`RenderingDevice`、`RD*`、`*RD`、`TextureStreaming`、OpenXR）在 C# 端一碰到就會丟例外；其他引擎類別的靜態初始化已逐一掃描通過（2026-12-28）。

已用未安裝匯出外掛的示範專案副本驗證 Debug 匯出並在瀏覽器執行（2026-12-28）；`-Release` 與 `-Serve` 參數尚未經腳本實測。

## 匯出與驗證

1. `dotnet build -c Debug`。
2. 建立 `export/` 資料夾後執行 `godot...mono.console.exe --headless --path . --export-debug Web export/index.html`（匯出預設 `export_libgodot=true`、`libgodot_library_type=0`）。
3. 在 `export/` 用 `python -m http.server <port> --bind 127.0.0.1` 供應，以瀏覽器開啟。
4. 已驗證：3D 場景、`GodotThread`、時區資料庫、加密、陣列操作皆正常；`index.wasm` 約 65 MB。

### Release 匯出

`--export-release Web <輸出>/index.html` 已通過並在瀏覽器執行示範專案（2026-12-27，沿用同一份 `template_release` 函式庫）。`index.wasm` 約 35 MB（debug 約 65 MB），整個輸出約 47 MB；首次匯出超過 10 分鐘。主控台只有自動化瀏覽器無法鎖定游標的錯誤。

## 注意事項

- 變更引擎或 GodotSharp 後，`.godot/mono/temp/obj/nothreads/ExportDebug` 下的 `linked`、`webcil`、`tmp-webcil`、`wasm` 會留存舊的 `GodotSharp.dll` 與 `dotnet.native`，必須刪除再匯出，否則改動不會生效。
- 外掛的 `dotnet publish` 路徑參數請用正斜線，結尾反斜線會破壞引號。
- 只驗證單執行緒、`lto=none`；多執行緒未測。
- 此成果不部署到編輯器測試目錄；編輯器本身沒有變動。
