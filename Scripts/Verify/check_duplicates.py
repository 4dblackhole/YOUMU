"""두 곳에 똑같이 적힌 코드(8줄 이상)를 찾고, 하나라도 있으면 실패합니다. 공용 함수·타입으로 뽑아 고칩니다.
범위는 style-config.json(check_style.py와 같음)입니다.

사용(저장소 어디서든):
    python Scripts/Verify/check_duplicates.py              # 검사. 위반이 있으면 종료 코드 1
    python Scripts/Verify/check_duplicates.py --self-test

주석·문자열을 지우고 빈칸을 뺀 줄이 같으면 같은 줄입니다(3글자 이하인 줄은 세지 않음). 함수 본문(머리 포함)만 보고,
문장이 두 줄이 안 되는 구간은 표·글자 목록·키 배열로 보고 넘깁니다. 그래서 선언 목록과 namespace의 표는 걸리지 않습니다.
이름만 바꾼 복사는 찾지 못합니다.

뽑으면 오히려 나빠지는 자리는 겹친 구간의 한쪽 안이나 바로 윗줄에 `// style-allow(duplicate-code): 이유`를 답니다.
"""
import os, re, sys

import check_style as style
from list_large_code import functions

RULE = 'duplicate-code'
LINES = 8
SHORTEST_LINE = 4
LEAST_STATEMENTS = 2
# A line that does something; a row of data (`{a, b},`, a key, an enumerator) holds none of these.
STATEMENT = re.compile(r';|\b(if|for|while|return|switch|else)\b|^auto|=\[')
ACCESS_LINE = re.compile(r'(public|private|protected):$')


def code_lines(raw):
    """(line number, text without spaces) of the lines inside functions that are compared."""
    code = style.strip(raw)
    inside = set()
    for _, first, _, last in functions(code):
        inside.update(range(first, last + 1))
    lines = []
    for number, text in enumerate(code.split('\n'), 1):
        text = re.sub(r'\s+', '', text)
        if number in inside and len(text) >= SHORTEST_LINE and not ACCESS_LINE.match(text):
            lines.append((number, text))
    return lines


def is_table(window):
    return sum(bool(STATEMENT.search(text)) for text in window) < LEAST_STATEMENTS


def clones(sources):
    """((file, first line, last line), (file, first line, last line), lines) of each run of LINES or more equal lines in
    two places, as long as it goes, for the {path: text} of `sources`."""
    files = {rel: code_lines(raw) for rel, raw in sorted(sources.items())}
    windows = {}
    for rel, lines in files.items():
        for i in range(len(lines) - LINES + 1):
            windows.setdefault(tuple(text for _, text in lines[i:i + LINES]), []).append((rel, i))
    covered, found = set(), []
    for window, places in windows.items():
        if len(places) < 2 or is_table(window):
            continue
        # Each later copy is compared with the first one: three copies are two findings, not three.
        first_file, first_index = places[0]
        for other_file, other_index in places[1:]:
            a, b, lines_a, lines_b = first_index, other_index, files[first_file], files[other_file]
            if (first_file, a, other_file, b) in covered:
                continue
            while a > 0 and b > 0 and lines_a[a - 1][1] == lines_b[b - 1][1]:
                a, b = a - 1, b - 1
            length = 0
            while a + length < len(lines_a) and b + length < len(lines_b) and lines_a[a + length][1] == lines_b[b + length][1]:
                length += 1
            covered.update((first_file, a + k, other_file, b + k) for k in range(length))
            if first_file == other_file:  # like rows one after another overlap themselves
                length = min(length, b - a)
            if length >= LINES:
                found.append(((first_file, lines_a[a][0], lines_a[a + length - 1][0]),
                              (other_file, lines_b[b][0], lines_b[b + length - 1][0]), length))
    return sorted(found)


def is_allowed(sources, place):
    rel, first, last = place
    lines = sources[rel].split('\n')
    return any(style.allowed(lines, number, RULE) for number in range(first, last + 1))


def violations(sources):
    return [c for c in clones(sources) if not (is_allowed(sources, c[0]) or is_allowed(sources, c[1]))]


def self_test():
    body = ''.join(f'    Step{i}(value);\n' for i in range(LINES))
    rows = ''.join(f'    values.push_back(\n        {{{i}, "name"}},\n' for i in range(LINES))
    table = ''.join(f'        {{{i}, {i}}},\n' for i in range(LINES + 2))
    sources = {
        'A.cpp': f'void A(int value)\n{{\n{body}}}\n',
        'B.cpp': f'// copied\nvoid B(int value)\n{{\n\n{body}}}\n',
        # Seven equal lines, a table inside a function, a namespace table and a declaration list: none is a copy.
        'C.cpp': 'void C(int value)\n{\n' + body.replace('Step7', 'Other') + '}\n',
        'D.cpp': f'auto D()\n{{\n    return Table{{\n{table}    }};\n}}\n',
        'E.cpp': f'auto E()\n{{\n    return Table{{\n{table}    }};\n}}\n',
        'F.h': f'constexpr int F[] = {{\n{table}}};\nclass F\n{{\n{body}}};\n',
        'G.h': f'constexpr int G[] = {{\n{table}}};\nclass G\n{{\n{body}}};\n',
    }
    failures = []
    found = [(a[0], b[0], length) for a, b, length in violations(sources)]
    if found != [('A.cpp', 'B.cpp', LINES)]:
        failures.append(f'expected only A.cpp == B.cpp, got {violations(sources)}')
    allowed = dict(sources)
    allowed['B.cpp'] = sources['B.cpp'].replace('    Step0', '    // style-allow(duplicate-code): the reason\n    Step0')
    if violations(allowed):
        failures.append(f'an allowed copy was listed: {violations(allowed)}')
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
    for rel in style.source_files(config):
        with open(os.path.join(style.REPO_ROOT, rel), encoding='utf-8-sig', errors='replace') as stream:
            sources[rel] = stream.read()
    found = violations(sources)
    for (file_a, first_a, last_a), (file_b, first_b, last_b), length in found:
        print(f'DUPLICATE FAIL {file_a}:{first_a}-{last_a} == {file_b}:{first_b}-{last_b} ({length} lines)')
    print(f'duplicates: 파일 {len(sources)}개 검사, 위반 {len(found)}개.')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
