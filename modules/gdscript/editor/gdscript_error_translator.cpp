/**************************************************************************/
/*  gdscript_error_translator.cpp                                         */
/**************************************************************************/

#include "gdscript_error_translator.h"

#include "core/string/translation_server.h"
#include "core/templates/local_vector.h"

namespace {

struct ErrorTemplate {
	String text;
	LocalVector<String> segments; // 長度為 types.size() + 1，各占位符之間的固定文字。
	LocalVector<char32_t> types; // 's'、'd'、'c'，或 'X'（%04X）。
	int literal_length = 0;
};

const char *const ERROR_TEMPLATE_TEXTS[] = {
#include "gdscript_error_templates.inc"
#include "gdscript_runtime_error_templates.inc"
};

const LocalVector<ErrorTemplate> &_get_templates() {
	static LocalVector<ErrorTemplate> templates = []() {
		LocalVector<ErrorTemplate> result;
		for (const char *raw : ERROR_TEMPLATE_TEXTS) {
			ErrorTemplate tpl;
			tpl.text = String::utf8(raw);
			String current;
			for (int i = 0; i < tpl.text.length(); i++) {
				const char32_t c = tpl.text[i];
				if (c == '%' && i + 1 < tpl.text.length()) {
					const char32_t n = tpl.text[i + 1];
					if (n == 's' || n == 'd' || n == 'c') {
						tpl.segments.push_back(current);
						tpl.literal_length += current.length();
						current = String();
						tpl.types.push_back(n);
						i += 1;
						continue;
					}
					if (tpl.text.substr(i + 1, 3) == "04X") {
						tpl.segments.push_back(current);
						tpl.literal_length += current.length();
						current = String();
						tpl.types.push_back('X');
						i += 3;
						continue;
					}
				}
				current += c;
			}
			tpl.segments.push_back(current);
			tpl.literal_length += current.length();
			result.push_back(tpl);
		}
		return result;
	}();
	return templates;
}

bool _is_hex_digit(char32_t p_c) {
	return (p_c >= '0' && p_c <= '9') || (p_c >= 'a' && p_c <= 'f') || (p_c >= 'A' && p_c <= 'F');
}

// 嘗試以範本比對訊息並取出各占位符的內容。
bool _match_template(const ErrorTemplate &p_tpl, const String &p_message, Vector<String> &r_args) {
	const int n = p_tpl.types.size();
	if (n == 0) {
		return p_message == p_tpl.segments[0];
	}
	if (!p_message.begins_with(p_tpl.segments[0])) {
		return false;
	}
	const String &suffix = p_tpl.segments[n];
	if (!p_message.ends_with(suffix)) {
		return false;
	}
	const int end_limit = p_message.length() - suffix.length();
	int pos = p_tpl.segments[0].length();
	if (pos > end_limit) {
		return false;
	}

	for (int i = 0; i < n; i++) {
		const char32_t type = p_tpl.types[i];
		const String &seg = p_tpl.segments[i + 1];
		const bool last = i == n - 1;
		String arg;

		if (type == 's') {
			if (last) {
				arg = p_message.substr(pos, end_limit - pos);
				pos = p_message.length();
			} else {
				if (seg.is_empty()) {
					return false;
				}
				const int found = p_message.find(seg, pos);
				if (found < 0 || found > end_limit) {
					return false;
				}
				arg = p_message.substr(pos, found - pos);
				pos = found + seg.length();
			}
		} else {
			int len = 0;
			if (type == 'c') {
				len = 1;
			} else if (type == 'X') {
				len = 4;
				for (int k = 0; k < 4; k++) {
					if (pos + k >= p_message.length() || !_is_hex_digit(p_message[pos + k])) {
						return false;
					}
				}
			} else { // 'd'
				if (pos < p_message.length() && p_message[pos] == '-') {
					len++;
				}
				int digits = 0;
				while (pos + len < p_message.length() && p_message[pos + len] >= '0' && p_message[pos + len] <= '9') {
					len++;
					digits++;
				}
				if (digits == 0) {
					return false;
				}
			}
			if (pos + len > p_message.length()) {
				return false;
			}
			arg = p_message.substr(pos, len);
			pos += len;
			if (p_message.substr(pos, seg.length()) != seg) {
				return false;
			}
			pos += seg.length();
		}
		r_args.push_back(arg);
	}
	return pos == p_message.length();
}

String _translate_arg(const String &p_arg) {
	Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_editor_domain();
	const String translated = domain->translate(StringName(p_arg), StringName("GDScript Error Arg"));
	return translated;
}

} // namespace

String GDScriptErrorTranslator::translate(const String &p_message) {
	TranslationServer *server = TranslationServer::get_singleton();
	if (!server || p_message.is_empty()) {
		return p_message;
	}

	const ErrorTemplate *best = nullptr;
	Vector<String> best_args;
	for (const ErrorTemplate &tpl : _get_templates()) {
		// 優先選擇固定文字較長（較具體）的範本；長度相同時選占位符較少者。
		if (best && (tpl.literal_length < best->literal_length || (tpl.literal_length == best->literal_length && tpl.types.size() >= best->types.size()))) {
			continue;
		}
		Vector<String> args;
		if (_match_template(tpl, p_message, args)) {
			best = &tpl;
			best_args = args;
		}
	}
	if (!best) {
		return p_message;
	}

	Ref<TranslationDomain> domain = server->get_editor_domain();
	const String translated = domain->translate(StringName(best->text), StringName("GDScript Error"));
	if (translated == best->text) {
		return p_message;
	}

	// 以位置（%N$s）或依序（%s）取代占位符；%s 型的參數會再嘗試翻譯成中文詞彙。
	String result;
	int sequential = 0;
	for (int i = 0; i < translated.length(); i++) {
		const char32_t c = translated[i];
		if (c != '%') {
			result += c;
			continue;
		}
		int j = i + 1;
		int index = -1;
		int digits_end = j;
		while (digits_end < translated.length() && translated[digits_end] >= '0' && translated[digits_end] <= '9') {
			digits_end++;
		}
		if (digits_end > j && digits_end < translated.length() && translated[digits_end] == '$') {
			index = translated.substr(j, digits_end - j).to_int() - 1;
			j = digits_end + 1;
		}
		char32_t type = 0;
		if (j < translated.length()) {
			if (translated.substr(j, 3) == "04X") {
				type = 'X';
				j += 3;
			} else if (translated[j] == 's' || translated[j] == 'd' || translated[j] == 'c') {
				type = translated[j];
				j += 1;
			}
		}
		if (type == 0) {
			result += c;
			continue;
		}
		if (index < 0) {
			index = sequential++;
		}
		if (index < 0 || index >= best_args.size()) {
			return p_message;
		}
		result += type == 's' ? _translate_arg(best_args[index]) : best_args[index];
		i = j - 1;
	}
	return result;
}
