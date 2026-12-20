/**************************************************************************/
/*  zh_tw_updater_config.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

// 自訂版更新器設定。搬運給其他自訂版時，只需修改此檔（或以 scons CPPDEFINES 覆寫）。

// 只查詢這個 GitHub 倉庫的 Releases，不會查詢上游 Godot。
#ifndef ZH_TW_UPDATER_REPO
#define ZH_TW_UPDATER_REPO "UlinRei/Godot-zh-tw"
#endif

// 此建置對應的發行標籤；發行新版時更新。格式：v<主>.<次>.<修>-zh-tw.<序號>。
#ifndef ZH_TW_UPDATER_CURRENT_TAG
#define ZH_TW_UPDATER_CURRENT_TAG "v4.8.0-zh-tw.1"
#endif

// 各平台發行資產檔名。
#ifndef ZH_TW_UPDATER_ASSET_WINDOWS
#define ZH_TW_UPDATER_ASSET_WINDOWS "Godot-zh-tw-windows-x86_64-mono-editor.zip"
#endif
#ifndef ZH_TW_UPDATER_ASSET_LINUX
#define ZH_TW_UPDATER_ASSET_LINUX "Godot-zh-tw-linux-x86_64-mono-editor.zip"
#endif
