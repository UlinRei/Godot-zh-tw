# C# Web 匯出（實驗，Godot 4.8）

本文件記錄以 LibGodot 方式匯出 C# 專案到 Web 的實驗流程。此功能尚未併入 `main`，也不屬於已採用的自訂功能；上游相關 PR 仍為 draft／open，不得對上游發表任何內容。

## 原理

上游 PR #123930 把 Godot 靜態連結成 LibGodot 函式庫，再由一般的 C# `browser-wasm` `dotnet publish` 流程連結成單一 wasm。專案端靠 `NoctemCat/GodotPRDemos`（分支 `libgodot_mono_web_minimal`，MIT）的 `DotNetLibGodot` 外掛匯出。

## 引擎端

- 引擎修改：自 `v4.8.0-zh-tw.2` 起併入 `upgrade/4.8`（原本機實驗分支 `upgrade/4.8-csharp-web` 的壓合）。匯出腳本預設仍使用 `Godot-web-48` 的編輯器，改用其他建置時以 `-EditorPath` 指定。
- 差異備份：`patches/engine-csharp-web-4.8.patch`（`git diff cd43399771 4a4597fcb9`）。
- 內容：套用上游 PR #123842、#123251、#123311、#121502、#123911、#123930，手動解決與 4.8 的衝突（`platform/web/SCsub`、`detect.py`、`web_libgodot.cpp`、`export_plugin.cpp`、`gd_mono.cpp`、`csharp_script.cpp`）。#123922 未套用。
- 額外修正：`godotsharp_initialize_marshaling_information` 的輸出參數由 `size_t*` 改為 `uint64_t*`（wasm32 上 `size_t` 為 32 位元，C# 端以 `ulong` 讀取）。
- 沒有 RenderingDevice 時仍註冊 `RenderingServer.get_rendering_device` 與 `create_local_rendering_device` 並回傳 null；否則 C# 的 `RenderingServer` 整個類別初始化失敗。
- `godot_js_eval` 加上 `__proxy: 'sync'`，多執行緒版的 `JavaScriptBridge.Eval` 才能取得 `window`。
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

多執行緒版另需：

- `LibGodotMain.cs`、`LibGodotPlatform.targets`：定義 `LIBGODOT_WEB_THREADS`，`WebMain` 改為非同步 `[JSExport]`。同步匯出會讓瀏覽器主執行緒空轉，啟動中建立執行緒會死結。
- `GodotBrigde.js`：`jsThreadBlockingMode` 改為 `DangerousAllowBlockingWait`（否則 `Thread.Start`、`Timer`、`await Task.Delay` 丟 `PlatformNotSupportedException`），並繞過 .NET 11 執行緒池死結（dotnet/runtime#136492、#133984）。
- `default/libs/library_godot_javascript_singleton.js`：同引擎端的 `godot_js_eval` 代理。

專案 csproj 使用 `Godot.NET.Sdk/4.8.0` 與本機 nuget 來源。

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
| `-Threads` | 匯出多執行緒版；預設輸出改為 `<專案>\build\web_mt` | 關閉 |
| `-Serve`、`-Port` | 匯出後啟動本機 HTTP 伺服器（`tools/serve_web.py`，附 COOP／COEP） | 連接埠 `8060` |
| `-Preset` | 沿用哪個匯出預設的篩選、資源清單與自訂 feature | Web 預設，其次第一個預設 |
| `-Clean` | 刪除暫存複本與套件快取；函式庫或 nupkg 變動時會自動執行 | 關閉 |
| `-EditorPath`、`-AddonPath`、`-NugetPath`、`-DotnetRoot`、`-EmsdkPath`、`-WorkRoot` | 工具鏈與暫存路徑 | 本文件記載的裝置 B 配置 |

腳本把專案複製到 `%TEMP%\godot-csharp-web`，外掛、`.csproj`（改為 `net11.0`）、`nuget.config`、`global.json` 與匯出預設只寫入複本。原專案只會多出輸出資料夾；輸出在專案內時會附上 `.gdignore`。指向專案資料夾外的 `ProjectReference` 不支援。

專案必須有包含該 `.csproj` 的 `.sln` 或 `.slnx`（位置依 `dotnet/project/solution_directory`，預設為專案根目錄）。缺少時 Godot 只會逐檔印出「no solution file」錯誤、仍回傳成功，因此腳本在建置前就停下（2026-12-31 以示範專案驗證：無方案檔、檔名不同但有引用、未引用三種情況）。

複本另外會做兩項調整：啟用 `JsonSerializerIsReflectionEnabledByDefault`（專案自行指定時以專案為準），並移除所有 `.gdextension`（Web 版未啟用 GDExtension）。

Web 版不存在的類別（`RenderingDevice`、`RD*`、`*RD`、`TextureStreaming`、OpenXR）在 C# 端一碰到就會丟例外；其他引擎類別的靜態初始化已逐一掃描通過（2026-12-28）。

已用未安裝匯出外掛的示範專案副本驗證 Debug 匯出並在瀏覽器執行（2026-12-28）；`-Release` 已經腳本實測；`-Serve` 參數尚未實測（伺服器腳本本身已測）。

## 多執行緒版（實驗）

```powershell
& "G:\Github Repository\Godot-zh-tw\tools\export_csharp_web.ps1" -ProjectPath . -Threads -Release -Serve
```

暫存複本與輸出資料夾和單執行緒版分開，不互相覆蓋。

### 建置

```powershell
scons platform=web target=template_release library_type=static_library module_mono_enabled=yes lto=none threads=yes proxy_to_pthread=yes disable_exceptions=yes ccflags="-sWASM_LEGACY_EXCEPTIONS=0" linkflags="-sWASM_LEGACY_EXCEPTIONS=0" -j12
```

產物 `bin/libgodot.web.template_release.wasm32.a` 與 `bin/godot.web.template_release.wasm32.mono.zip`，複製到外掛 `platform/web/template_{release,debug}/`。另需 NuGet 套件 `Microsoft.NETCore.App.Runtime.Mono.multithread.browser-wasm` 11.0.0-rc.3（約 26 MB，首次還原時下載）。

`proxy_to_pthread=yes` 是必要的：.NET 多執行緒版的受控程式（連同 Godot）跑在 Web Worker，引擎需把 DOM 呼叫轉回主執行緒。

### 驗證結果（示範專案，Chromium，2026-12-29）

通過：啟動與 3D 畫面、`OS.HasFeature("threads")`、`Thread`、`Timer`、`Task.Run`、`Task.Delay`、`ResourceLoader.LoadThreadedRequest`、`JavaScriptBridge.Eval`、`ClientWebSocket`（本機回音伺服器）、滑鼠與鍵盤輸入、`user://` 重新載入後保留、AudioWorklet 混音；C# 阻塞 5 秒期間瀏覽器主執行緒沒有超過 300 ms 的停頓。

未測：Firefox、Safari、行動瀏覽器、itch.io、實際的 Photon 與 OAuth、GDScript 以外的 `JavaScriptBridge.GetInterface`／`CreateCallback`（未代理，預期無法使用）。

### 限制

- 只有分頁不再凍結；Godot 主迴圈被同步工作占住時，畫面與依賴主迴圈的網路服務仍會停住。
- .NET 的 WASM 多執行緒尚屬實驗功能，不受官方支援；更新 .NET 版本後需重測。

### Worker 錯誤排查（2026-12-30）

暗夜集會回報建立 Photon 房間時出現 `worker sent an error! undefined:undefined`。示範專案（Debug 與 Release）未能重現：一次開 30 至 120 個執行緒、同時多條 `ClientWebSocket`（含執行緒池呼叫）皆正常；約 300 個執行緒時分頁記憶體不足當掉，訊息不同。原因尚未確認。

`GodotBrigde.js` 現在會在 Worker 出錯時另印 `[LibGodot] Worker 錯誤 #N`，含使用中與閒置的執行緒數。回報時請一併附上這幾行。此訊息尚未在實際出錯情境驗證過。

### 部署需求

- 網頁本身需回應 `Cross-Origin-Opener-Policy: same-origin` 與 `Cross-Origin-Embedder-Policy: require-corp`（或 `credentialless`，Safari 不支援）。
- 跨來源資源以 `fetch` 載入時需有 `Access-Control-Allow-Origin`；以標籤直接載入時需有 `Cross-Origin-Resource-Policy: cross-origin`。
- itch.io 需勾選嵌入設定的 SharedArrayBuffer 支援。
- COOP 會切斷與彈出視窗的 `window.opener`；另開分頁後以伺服器端輪詢完成的登入流程不受此影響，依賴 `postMessage` 回傳的流程會失效。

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
- 只驗證 `lto=none`。
- 此成果不部署到編輯器測試目錄；編輯器本身沒有變動。
