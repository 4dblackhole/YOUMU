"""Client 코드가 글자 그대로 부르는 화면 글자 키(`Get("...")`, `Format("...")`)가 영어 표(en.ini)에 있는지 확인합니다.
빌드가 필요 없어 PR 전에 돌립니다. RunLanguageFileTests.ps1, VerifyAll.ps1, 도메인 CI가 같이 씁니다.

사용(저장소 어디서든):
    python Scripts/Verify/check_text_keys.py              # 검사. 없는 키가 있으면 종료 코드 1
    python Scripts/Verify/check_text_keys.py --self-test  # 일부러 뺀 키를 잡는지 확인

변수로 만든 키(`Get(key)`)는 보지 못합니다.
"""
import os, re, sys, tempfile

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCE_DIR = 'Client'
SKIPPED_FOLDER = 'Assets'
EXTENSIONS = ('.cpp', '.h')
DEFAULTS_PATH = 'Client/Texts/Languages/en.ini'
SECTION = re.compile(r'^\[([^\]]+)\]$')
ENTRY = re.compile(r'^([A-Za-z0-9_.-]+)=')
LOOKUP = re.compile(r'(?:\.|->)(?:Get|Format)\("([^"]+)"')


def default_keys(path):
    """`Section.key` of every entry of a language table."""
    keys, section = set(), ''
    with open(path, encoding='utf-8-sig') as table:
        for line in table.read().splitlines():
            header = SECTION.match(line)
            if header:
                section = header.group(1)
                continue
            entry = ENTRY.match(line)
            if entry:
                keys.add(section + '.' + entry.group(1))
    return keys


def lookups(root):
    """(file, line, key) of every literal lookup in the Client sources under `root`."""
    for folder, folders, names in os.walk(os.path.join(root, SOURCE_DIR)):
        folders[:] = sorted(name for name in folders if name != SKIPPED_FOLDER)
        for name in sorted(names):
            if not name.endswith(EXTENSIONS):
                continue
            path = os.path.join(folder, name)
            with open(path, encoding='utf-8-sig', errors='replace') as source:
                code = source.read()
            for match in LOOKUP.finditer(code):
                line = code.count('\n', 0, match.start()) + 1
                yield os.path.relpath(path, root).replace('\\', '/'), line, match.group(1)


def missing_keys(root):
    keys = default_keys(os.path.join(root, DEFAULTS_PATH))
    found = list(lookups(root))
    return [use for use in found if use[2] not in keys], len(found)


def self_test():
    with tempfile.TemporaryDirectory() as root:
        def write(path, content):
            full = os.path.join(root, path)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, 'w', encoding='utf-8') as file:
                file.write(content)

        write(DEFAULTS_PATH, '\ufeff[Menu]\ntitle=Title\ncount={0} songs\n')
        write('Client/App/Present.cpp', 'texts.Get("Menu.title"); texts_->Format("Menu.count", 2);\n')
        write('Client/NewFolder/Sub/Missing.h', '// line 1\ntexts.Get("Menu.absent");\ntexts.Format("menu.title", 1);\n')
        write('Client/Assets/Ignored.cpp', 'texts.Get("Menu.ignored");\n')
        write('Client/App/NotALookup.cpp', 'Get("Menu.freeFunction"); options.Set("Menu.other", 1); texts.Get(key);\n')
        missing, count = missing_keys(root)
        expected = [('Client/NewFolder/Sub/Missing.h', 2, 'Menu.absent'),
                    ('Client/NewFolder/Sub/Missing.h', 3, 'menu.title')]
        if missing != expected or count != 4:
            print('SELF-TEST FAILED: missing=%r count=%d' % (missing, count))
            return 1
    print('self-test passed')
    return 0


def main():
    if '--self-test' in sys.argv:
        return self_test()
    missing, count = missing_keys(REPO_ROOT)
    for path, line, key in missing:
        print('%s:%d: missing English UI key: %s' % (path, line, key))
    print('TOTAL %d missing of %d literal UI keys' % (len(missing), count))
    # No lookup at all means the pattern or the folder moved, not that every key is present.
    return 1 if missing or not count else 0


if __name__ == '__main__':
    sys.exit(main())
