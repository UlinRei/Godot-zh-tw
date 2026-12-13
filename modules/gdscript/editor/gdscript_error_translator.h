/**************************************************************************/
/*  gdscript_error_translator.h                                           */
/**************************************************************************/

#pragma once

#include "core/string/ustring.h"

// 將 GDScript 解析器／分析器／分詞器產生的英文錯誤訊息，依編輯器語言翻譯並附上修正提示。
// 翻譯內容位於編輯器翻譯的 "GDScript Error" 與 "GDScript Error Arg" 語境。
// 找不到對應範本或翻譯時，原樣回傳英文訊息。
class GDScriptErrorTranslator {
public:
	static String translate(const String &p_message);
};
