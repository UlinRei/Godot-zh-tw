def can_build(env, platform):
    # 僅編輯器需要；依賴 zip 模組（ZIPReader）解壓縮更新包。
    return env.editor_build and env["minizip"]


def configure(env):
    pass


def get_doc_classes():
    return ["ZhTwUpdateButton"]


def get_doc_path():
    return "doc_classes"
