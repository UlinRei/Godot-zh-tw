/**************************************************************************/
/*  zh_tw_update_button.cpp                                               */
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
#include "zh_tw_update_button.h"

#include "zh_tw_updater_config.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "editor/file_system/editor_paths.h"
#include "editor/settings/editor_settings.h"
#include "modules/zip/zip_reader.h"
#include "scene/gui/box_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/http_request.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

String ZhTwUpdateButton::_get_asset_name() {
#if defined(WINDOWS_ENABLED)
	return ZH_TW_UPDATER_ASSET_WINDOWS;
#elif defined(LINUXBSD_ENABLED)
	return ZH_TW_UPDATER_ASSET_LINUX;
#else
	return String();
#endif
}

bool ZhTwUpdateButton::_parse_tag(const String &p_tag, Vector<int> &r_parts) {
	// 例：v4.7.2-zh-tw.4 -> [4, 7, 2, 4]。
	String s = p_tag.strip_edges().trim_prefix("v").replace("-zh-tw.", ".");
	const PackedStringArray bits = s.split(".");
	if (bits.size() != 4) {
		return false;
	}
	r_parts.clear();
	for (const String &bit : bits) {
		if (bit.is_empty() || !bit.is_valid_int()) {
			return false;
		}
		r_parts.push_back(bit.to_int());
	}
	return true;
}

bool ZhTwUpdateButton::_is_newer(const String &p_latest, const String &p_current) {
	Vector<int> latest;
	Vector<int> current;
	if (!_parse_tag(p_latest, latest) || !_parse_tag(p_current, current)) {
		return false;
	}
	for (int i = 0; i < 4; i++) {
		if (latest[i] != current[i]) {
			return latest[i] > current[i];
		}
	}
	return false;
}

void ZhTwUpdateButton::_check() {
	check_http->request("https://api.github.com/repos/" ZH_TW_UPDATER_REPO "/releases/latest", PackedStringArray({ "Accept: application/vnd.github+json" }));
}

void ZhTwUpdateButton::_check_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (p_result != OK || p_response_code != 200) {
		return; // 檢查失敗時保持安靜，不干擾使用。
	}
	const Variant parsed = JSON::parse_string(String::utf8((const char *)p_body.ptr(), p_body.size()));
	if (parsed.get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary release = parsed;
	latest_tag = release.get("tag_name", "");
	release_url = release.get("html_url", "");
	if (!_is_newer(latest_tag, ZH_TW_UPDATER_CURRENT_TAG)) {
		return;
	}

	asset_url = String();
	asset_sha256 = String();
	const String asset_name = _get_asset_name();
	const Array assets = release.get("assets", Array());
	for (const Variant &a : assets) {
		const Dictionary asset = a;
		if (!asset_name.is_empty() && String(asset.get("name", "")) == asset_name) {
			asset_url = asset.get("browser_download_url", "");
			asset_sha256 = String(asset.get("digest", "")).trim_prefix("sha256:").to_lower();
			break;
		}
	}

	notes_label->set_text(String(release.get("body", "")).strip_edges());
	set_text(vformat(TTR("Custom build update available: %s"), latest_tag));
	set_tooltip_text(TTR("Click to view the release notes and update."));
	show();
}

void ZhTwUpdateButton::pressed() {
	if (downloading) {
		return;
	}
	const bool can_auto = !asset_url.is_empty() && asset_sha256.length() == 64;
	dialog->set_title(vformat(TTR("Update to %s"), latest_tag));
	dialog->get_ok_button()->set_visible(can_auto);
	_set_status(can_auto ? TTR("The update will be downloaded, verified with SHA-256, then applied after the editor closes. Only engine files are replaced.") : TTR("No verifiable download for this platform was found. Please open the release page to download manually."));
	progress->hide();
	dialog->popup_centered(Size2(640, 420) * EDSCALE);
}

void ZhTwUpdateButton::_set_status(const String &p_text, bool p_error) {
	status_label->set_text(p_text);
	status_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(p_error ? SNAME("error_color") : SNAME("font_color"), EditorStringName(Editor)));
}

void ZhTwUpdateButton::_finish_with_error(const String &p_text) {
	downloading = false;
	set_process(false);
	progress->hide();
	dialog->get_ok_button()->set_disabled(false);
	_set_status(p_text, true);
}

void ZhTwUpdateButton::_dialog_action(const String &p_action) {
	if (p_action == "open_release") {
		OS::get_singleton()->shell_open(release_url);
	}
}

void ZhTwUpdateButton::_dialog_confirmed() {
	if (downloading) {
		return;
	}
	const String dir = EditorPaths::get_singleton()->get_cache_dir().path_join("zh_tw_update");
	DirAccess::make_dir_recursive_absolute(dir);
	{
		Ref<DirAccess> clean = DirAccess::open(dir);
		if (clean.is_valid()) {
			clean->erase_contents_recursive();
		}
	}
	download_path = dir.path_join("package.zip");

	downloading = true;
	dialog->popup_centered(Size2(640, 420) * EDSCALE); // 下載期間保持視窗開啟以顯示進度。
	dialog->get_ok_button()->set_disabled(true);
	progress->set_value(0);
	progress->show();
	_set_status(TTR("Downloading..."));
	download_http->set_download_file(download_path);
	if (download_http->request(asset_url) != OK) {
		_finish_with_error(TTR("Failed to start the download."));
		return;
	}
	set_process(true);
}

void ZhTwUpdateButton::_download_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	set_process(false);
	if (p_result != OK || p_response_code != 200) {
		_finish_with_error(vformat(TTR("Download failed (result %d, HTTP %d)."), p_result, p_response_code));
		return;
	}

	_set_status(TTR("Verifying..."));
	if (FileAccess::get_sha256(download_path).to_lower() != asset_sha256) {
		_finish_with_error(TTR("SHA-256 verification failed. The update was not applied."));
		return;
	}

	_set_status(TTR("Extracting..."));
	const String stage = download_path.get_base_dir().path_join("stage");
	DirAccess::make_dir_recursive_absolute(stage);
	if (_extract(download_path, stage) != OK) {
		_finish_with_error(TTR("Failed to extract the update package."));
		return;
	}

	const String root = _find_content_root(stage);
	if (_write_script_and_run(root) != OK) {
		_finish_with_error(TTR("Failed to start the update helper. The update was not applied."));
		return;
	}

	_set_status(TTR("Restarting to apply the update..."));
	get_tree()->quit();
}

Error ZhTwUpdateButton::_extract(const String &p_zip, const String &p_stage) {
	Ref<ZIPReader> zip;
	zip.instantiate();
	if (zip->open(p_zip) != OK) {
		return ERR_FILE_CANT_OPEN;
	}
	const PackedStringArray files = zip->get_files();
	for (const String &f : files) {
		// 防止路徑穿越。
		if (f.begins_with("/") || f.contains("..") || f.contains(":") || f.contains("\\")) {
			zip->close();
			return ERR_INVALID_DATA;
		}
		if (f.ends_with("/")) {
			DirAccess::make_dir_recursive_absolute(p_stage.path_join(f));
			continue;
		}
		const String target = p_stage.path_join(f);
		DirAccess::make_dir_recursive_absolute(target.get_base_dir());
		const PackedByteArray data = zip->read_file(f, true);
		Ref<FileAccess> out = FileAccess::open(target, FileAccess::WRITE);
		if (out.is_null()) {
			zip->close();
			return ERR_FILE_CANT_WRITE;
		}
		out->store_buffer(data);
	}
	zip->close();
	return OK;
}

String ZhTwUpdateButton::_find_content_root(const String &p_dir) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return p_dir;
	}
	int files = 0;
	Vector<String> dirs;
	da->list_dir_begin();
	for (String n = da->get_next(); !n.is_empty(); n = da->get_next()) {
		if (n == "." || n == "..") {
			continue;
		}
		if (da->current_is_dir()) {
			dirs.push_back(n);
		} else {
			files++;
		}
	}
	da->list_dir_end();
	if (files == 0 && dirs.size() == 1) {
		return _find_content_root(p_dir.path_join(dirs[0]));
	}
	return p_dir;
}

Error ZhTwUpdateButton::_write_script_and_run(const String &p_root) {
	const String cur_exe = OS::get_singleton()->get_executable_path();
	const String install_dir = cur_exe.get_base_dir();

	// 在更新包中找出編輯器與 console 執行檔。
	String new_editor;
	String new_console;
	{
		Ref<DirAccess> da = DirAccess::open(p_root);
		ERR_FAIL_COND_V(da.is_null(), ERR_FILE_CANT_OPEN);
		da->list_dir_begin();
		for (String n = da->get_next(); !n.is_empty(); n = da->get_next()) {
			if (da->current_is_dir() || !n.to_lower().begins_with("godot")) {
				continue;
			}
#ifdef WINDOWS_ENABLED
			if (n.get_extension().to_lower() != "exe") {
				continue;
			}
			(n.to_lower().contains("console") ? new_console : new_editor) = n;
#else
			if (!n.get_extension().is_empty()) {
				continue;
			}
			new_editor = n;
#endif
		}
		da->list_dir_end();
	}
	if (new_editor.is_empty()) {
		return ERR_FILE_NOT_FOUND;
	}

	const String script_dir = p_root.get_base_dir();
	const String log_path = EditorPaths::get_singleton()->get_cache_dir().path_join("zh_tw_update").path_join("update.log");
	const String pid = itos(OS::get_singleton()->get_process_id());

#ifdef WINDOWS_ENABLED
	auto q = [](const String &p_path) {
		return "'" + p_path.replace("/", "\\").replace("'", "''") + "'";
	};
	// 目前 console 執行檔：與編輯器同名加 _console；找不到則使用更新包內的檔名。
	String cur_console;
	if (!new_console.is_empty()) {
		const String guess = cur_exe.get_basename() + "_console.exe";
		cur_console = FileAccess::exists(guess) ? guess : install_dir.path_join(new_console);
	}

	String script;
	script += "$log = " + q(log_path) + "\r\n";
	script += "function Log($m) { Add-Content -Path $log -Value (\"{0} {1}\" -f (Get-Date -Format s), $m) -Encoding UTF8 }\r\n";
	script += "try { Wait-Process -Id " + pid + " -Timeout 120 -ErrorAction SilentlyContinue } catch {}\r\n";
	script += "$ok = $true\r\n";
	script += "function CopyRetry($src, $dst) { for ($i = 0; $i -lt 40; $i++) { try { Copy-Item -LiteralPath $src -Destination $dst -Force -ErrorAction Stop; return $true } catch { Start-Sleep -Milliseconds 500 } }; Log \"copy failed: $src\"; return $false }\r\n";
	script += "if (-not (CopyRetry " + q(p_root.path_join(new_editor)) + " " + q(cur_exe) + ")) { $ok = $false }\r\n";
	if (!new_console.is_empty()) {
		script += "if (-not (CopyRetry " + q(p_root.path_join(new_console)) + " " + q(cur_console) + ")) { $ok = $false }\r\n";
	}
	script += "foreach ($d in 'GodotSharp', 'Fonts') { $s = Join-Path " + q(p_root) + " $d; if (Test-Path -LiteralPath $s) { robocopy $s (Join-Path " + q(install_dir) + " $d) /MIR /NFL /NDL /NJH /NJS /NP | Out-Null; if ($LASTEXITCODE -ge 8) { $ok = $false; Log \"robocopy failed: $d\" } } }\r\n";
	script += "Log (\"done ok=\" + $ok)\r\n";
	script += "Start-Process -FilePath " + q(cur_exe) + "\r\n";

	const String script_path = script_dir.path_join("apply_update.ps1");
	{
		Ref<FileAccess> f = FileAccess::open(script_path, FileAccess::WRITE);
		ERR_FAIL_COND_V(f.is_null(), ERR_FILE_CANT_WRITE);
		f->store_buffer(String("\uFEFF" + script).to_utf8_buffer());
	}
	List<String> args;
	args.push_back("-NoProfile");
	args.push_back("-ExecutionPolicy");
	args.push_back("Bypass");
	args.push_back("-WindowStyle");
	args.push_back("Hidden");
	args.push_back("-File");
	args.push_back(script_path.replace("/", "\\"));
	return OS::get_singleton()->create_process("powershell.exe", args);
#else
	auto q = [](const String &p_path) {
		return "'" + p_path.replace("'", "'\\''") + "'";
	};
	String script = "#!/bin/sh\n";
	script += "while kill -0 " + pid + " 2>/dev/null; do sleep 0.5; done\n";
	script += "cp -f " + q(p_root.path_join(new_editor)) + " " + q(cur_exe) + " || echo \"copy failed\" >> " + q(log_path) + "\n";
	script += "chmod +x " + q(cur_exe) + "\n";
	script += "for d in GodotSharp Fonts; do if [ -d " + q(p_root) + "/$d ]; then rm -rf " + q(install_dir) + "/$d; cp -r " + q(p_root) + "/$d " + q(install_dir) + "/$d; fi; done\n";
	script += "nohup " + q(cur_exe) + " >/dev/null 2>&1 &\n";

	const String script_path = script_dir.path_join("apply_update.sh");
	{
		Ref<FileAccess> f = FileAccess::open(script_path, FileAccess::WRITE);
		ERR_FAIL_COND_V(f.is_null(), ERR_FILE_CANT_WRITE);
		f->store_string(script);
	}
	List<String> args;
	args.push_back(script_path);
	return OS::get_singleton()->create_process("/bin/sh", args);
#endif
}

void ZhTwUpdateButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PROCESS: {
			if (downloading && download_http->get_body_size() > 0) {
				progress->set_max(download_http->get_body_size());
				progress->set_value(download_http->get_downloaded_bytes());
			}
		} break;

		case NOTIFICATION_READY: {
			if (int(EDITOR_GET("network/connection/network_mode")) == EditorSettings::NETWORK_ONLINE) {
				_check();
			}
		} break;
	}
}

ZhTwUpdateButton::ZhTwUpdateButton() {
	set_underline_mode(UNDERLINE_MODE_ON_HOVER);
	set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	hide(); // 有新版本時才顯示。

	check_http = memnew(HTTPRequest);
	check_http->set_timeout(10.0);
	add_child(check_http);
	check_http->connect("request_completed", callable_mp(this, &ZhTwUpdateButton::_check_completed));

	download_http = memnew(HTTPRequest);
	download_http->set_use_threads(true);
	add_child(download_http);
	download_http->connect("request_completed", callable_mp(this, &ZhTwUpdateButton::_download_completed));

	dialog = memnew(ConfirmationDialog);
	dialog->set_ok_button_text(TTR("Update Now"));
	dialog->get_cancel_button()->set_text(TTR("Later"));
	dialog->add_button(TTR("Open Release Page"), false, "open_release");
	add_child(dialog);
	dialog->connect(SceneStringName(confirmed), callable_mp(this, &ZhTwUpdateButton::_dialog_confirmed));
	dialog->connect("custom_action", callable_mp(this, &ZhTwUpdateButton::_dialog_action));

	VBoxContainer *vb = memnew(VBoxContainer);
	dialog->add_child(vb);
	Label *notes_title = memnew(Label(TTR("Release notes:")));
	vb->add_child(notes_title);
	notes_label = memnew(RichTextLabel);
	notes_label->set_v_size_flags(SIZE_EXPAND_FILL);
	notes_label->set_custom_minimum_size(Size2(0, 220));
	vb->add_child(notes_label);
	status_label = memnew(Label);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	vb->add_child(status_label);
	progress = memnew(ProgressBar);
	progress->hide();
	vb->add_child(progress);
}
