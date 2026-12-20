/**************************************************************************/
/*  zh_tw_update_button.h                                                 */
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

#include "scene/gui/link_button.h"

class ConfirmationDialog;
class HTTPRequest;
class Label;
class ProgressBar;
class RichTextLabel;

// 專案管理員頁尾的「有新版本」提示，並提供下載、驗證與替換。只查詢設定中的單一 GitHub 倉庫。
class ZhTwUpdateButton : public LinkButton {
	GDCLASS(ZhTwUpdateButton, LinkButton);

	HTTPRequest *check_http = nullptr;
	HTTPRequest *download_http = nullptr;
	ConfirmationDialog *dialog = nullptr;
	RichTextLabel *notes_label = nullptr;
	Label *status_label = nullptr;
	ProgressBar *progress = nullptr;

	String latest_tag;
	String release_url;
	String asset_url;
	String asset_sha256;
	String download_path;
	bool downloading = false;

	static String _get_asset_name();
	static bool _parse_tag(const String &p_tag, Vector<int> &r_parts);
	static bool _is_newer(const String &p_latest, const String &p_current);

	void _check();
	void _check_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _dialog_confirmed();
	void _dialog_action(const String &p_action);
	void _download_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _set_status(const String &p_text, bool p_error = false);
	void _finish_with_error(const String &p_text);

	Error _extract(const String &p_zip, const String &p_stage);
	static String _find_content_root(const String &p_dir);
	Error _write_script_and_run(const String &p_root);

protected:
	void _notification(int p_what);
	virtual void pressed() override;

public:
	ZhTwUpdateButton();
};
