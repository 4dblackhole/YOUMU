"""같은 색 값을 여러 곳에 직접 적은 자리를 찾고, 하나라도 있으면 실패합니다. 공용 색 표(UiColors·UiTheme)에 있는 값이나
두 파일 이상에 적힌 값은 표의 이름으로 씁니다. 값이 같아도 뜻이 다르면 표에 뜻이 다른 이름을 둡니다.
범위는 style-config.json(check_style.py와 같음)입니다.

사용(저장소 어디서든):
    python Scripts/Verify/check_colors.py              # 검사. 위반이 있으면 종료 코드 1
    python Scripts/Verify/check_colors.py --self-test

`Rgb(0xRRGGBB)`처럼 16진수로 적은 색만 셉니다(불투명도는 가리지 않음). `{1, 1, 1, .5F}`처럼 소수로 적은 색은
표의 값을 읽을 때만 씁니다. 고칠 수 없는 자리는 그 줄이나 바로 윗줄에 `// style-allow(shared-colour): 이유`를 답니다.
"""
import os, re, sys

import check_style as style

RULE = 'shared-colour'
TABLE_FILES = ('Client/Presentation/UiColors.h', 'Client/Presentation/UiTheme.h', 'Client/Presentation/UiTheme.cpp')
HEX = re.compile(r'\b\w*(?:Rgb|Color|ColorF)\s*[({]\s*0[xX]([0-9A-Fa-f]{6})\b')
NUMBER = r'(\d*\.?\d+)\.?[Ff]?'
FLOATS = re.compile(r'\{\s*' + r'\s*,\s*'.join([NUMBER] * 4) + r'\s*\}')


def hex_colours(code):
    """(RRGGBB, line) of every colour written in hexadecimal in stripped code."""
    for match in HEX.finditer(code):
        yield match.group(1).upper(), style.line_of(code, match.start())


def table_colours(code):
    """The RRGGBB values a table file names, in hexadecimal or as four fractions."""
    values = {value for value, _ in hex_colours(code)}
    for match in FLOATS.finditer(code):
        parts = [float(part) for part in match.groups()]
        if all(part <= 1 for part in parts):
            values.add(''.join('%02X' % round(part * 255) for part in parts[:3]))
    return values


def violations(sources):
    """(file, line, value, why) for the files of `sources`, a {path: text} of the whole scope."""
    table, uses, files_of = set(), [], {}
    for rel, raw in sources.items():
        code = style.strip(raw)
        if rel in TABLE_FILES:
            table |= table_colours(code)
            continue
        for value, line in hex_colours(code):
            uses.append((rel, line, value))
            files_of.setdefault(value, set()).add(rel)
    found = []
    for rel, line, value in sorted(uses):
        shared = len(files_of[value])
        if value not in table and shared < 2:
            continue
        if style.allowed(sources[rel].split('\n'), line, RULE):
            continue
        why = 'is in the shared colour table' if value in table else f'is written in {shared} files'
        found.append((rel, line, value, why))
    return found


def self_test():
    sources = {
        TABLE_FILES[0]: 'inline constexpr auto Brand = Rgb(0x1F4C99);\ninline constexpr Color Ink{.08F, .28F, .52F, 1};\n'
                        'constexpr Rect Box{1, 2, 3, 4};\n',
        'Client/A.cpp': 'auto a = ui_colors::Rgb(0x1f4c99, .5F);\nauto b = Rgb(0x144785);\n',
        'Client/B.cpp': 'auto a = ResultColor(0x14478A);\nauto b = Rgb(0xABCDEF);\n// Rgb(0x1F4C99)\n'
                        'auto c = Rgb(0xABCDEF);\nauto d = L"Rgb(0x1F4C99)";\n',
        'Client/C.h': 'auto a = D2D1::ColorF(0x14478A);\nauto b = Rgb(0x010203);\n'
                      'auto c = Rgb(0x1F4C99); // style-allow(shared-colour): the sample the test needs\n',
    }
    expected = [('Client/A.cpp', 1, '1F4C99'), ('Client/A.cpp', 2, '144785'), ('Client/B.cpp', 1, '14478A'), ('Client/C.h', 1, '14478A')]
    found = [entry[:3] for entry in violations(sources)]
    failures = []
    if found != expected:
        failures.append(f'expected {expected}, got {found}')
    if table_colours(style.strip(sources[TABLE_FILES[0]])) != {'1F4C99', '144785'}:
        failures.append(f'table values: {table_colours(style.strip(sources[TABLE_FILES[0]]))}')
    for message in failures:
        print('SELF-TEST FAIL', message)
    if failures:
        return 1
    print('self-test passed')
    return 0


def main(argv):
    try:  # a console without Korean glyphs must not stop the check
        sys.stdout.reconfigure(errors='replace')
    except AttributeError:
        pass
    if '--self-test' in argv:
        return self_test()
    config = style.load_json(style.CONFIG_PATH, None)
    if config is None:
        print(f'style-config.json이 없습니다: {style.CONFIG_PATH}')
        return 2
    sources = {}
    for rel in sorted(style.source_files(config)):
        with open(os.path.join(style.REPO_ROOT, rel), encoding='utf-8-sig', errors='replace') as stream:
            sources[rel] = stream.read()
    missing = [rel for rel in TABLE_FILES if rel not in sources]
    if missing:  # a moved table would pass every use of its colours
        print(f'색 표 파일이 없습니다: {", ".join(missing)}')
        return 2
    found = violations(sources)
    for rel, line, value, why in found:
        print(f'COLOR FAIL {rel}:{line}: 0x{value} {why}')
    print(f'colours: 파일 {len(sources)}개 검사, 위반 {len(found)}개.')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
