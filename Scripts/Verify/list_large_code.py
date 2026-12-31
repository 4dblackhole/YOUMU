"""크기 기준(Docs/Design/Principles.md "읽기 쉬운 코드": 파일 600줄, 함수 80줄)을 넘는 것을 보여 줍니다.
목록만 보여 주고 실패시키지 않습니다. 범위는 style-config.json(check_style.py와 같음)입니다.

사용(저장소 어디서든):
    python Scripts/Verify/list_large_code.py                    # 넘는 파일과 함수 전부
    python Scripts/Verify/list_large_code.py --changed [기준]   # 기준(기본 origin/main)보다 새로 넘었거나 커진 것만
    python Scripts/Verify/list_large_code.py --self-test

파일은 모든 줄을, 함수는 본문의 `{` 줄부터 `}` 줄까지를 셉니다. 정확한 문법 분석은 아닙니다.
"""
import os, re, subprocess, sys

import check_style as style

FILE_LINES = 600
FUNCTION_LINES = 80
# `Type() : member_{1} {`: the body follows a braced member initializer instead of a `)`.
CONSTRUCTOR_INITIALIZERS = re.compile(r'\)\s*(noexcept\s*)?:(?!:)')
FUNCTION_NAME = re.compile(r'(operator\s*[^\w\s(]*|[\w:~]+)\s*$')


def functions(code):
    """(name, line, `{` line, `}` line) of every function body in stripped code, outermost bodies only; `line` is
    where its parameters start."""
    stack, start = [], 0
    for i, c in enumerate(code):
        if c == '{':
            top = stack[-1][0] if stack else 'ns'
            header = code[start:i]
            kind = style.classify(header, top)
            if kind == 'init' and CONSTRUCTOR_INITIALIZERS.search(header) and header.rstrip().endswith('}'):
                kind = 'func'
            stack.append((kind, i, start))
            if kind != 'init':  # a braced initializer stays part of its declaration
                start = i + 1
        elif c == '}' and stack:
            kind, opened, header_start = stack.pop()
            if kind == 'func':
                parameters = code.find('(', header_start, opened)
                name = FUNCTION_NAME.search(code[header_start:parameters])
                line = style.line_of(code, parameters if parameters >= 0 else opened)
                yield (name.group(1) if name else 'lambda', line, style.line_of(code, opened), style.line_of(code, i))
            if kind != 'init':
                start = i + 1
        elif c == ';' and (not stack or stack[-1][0] != 'init'):
            start = i + 1


def measure(raw):
    """(file length, the functions over the limit) of one file's text."""
    large = [(name, line, last - opened + 1) for name, line, opened, last in functions(style.strip(raw))
             if last - opened + 1 > FUNCTION_LINES]
    return len(raw.splitlines()), large


def grown(before, after):
    """What of `after` is new or larger than in `before`, both as measure() gives them: the file length when it is
    over the limit and grew, and the functions that grew. Functions of one name are matched longest first."""
    file_grew = after[0] > FILE_LINES and after[0] > before[0]
    old = {}
    for name, _, length in before[1]:
        old.setdefault(name, []).append(length)
    for lengths in old.values():
        lengths.sort(reverse=True)
    larger = []
    for name, line, length in sorted(after[1], key=lambda f: -f[2]):
        previous = old.get(name)
        if not previous or length > previous.pop(0):
            larger.append((name, line, length))
    return file_grew, larger


def read(rel):
    with open(os.path.join(style.REPO_ROOT, rel), encoding='utf-8-sig', errors='replace') as stream:
        return stream.read()


def git(*arguments):
    return subprocess.run(['git', *arguments], cwd=style.REPO_ROOT, capture_output=True, encoding='utf-8-sig',
                          errors='replace')


def measure_at(commit, rel):
    shown = git('show', f'{commit}:{rel}')
    return measure(shown.stdout) if shown.returncode == 0 else (0, [])  # a new file


def report(files, functions_found):
    print(f'파일 {FILE_LINES}줄 초과: {len(files)}개')
    for length, rel in sorted(files, key=lambda f: (-f[0], f[1])):
        print(f'  {length:5}  {rel}')
    print(f'함수 {FUNCTION_LINES}줄 초과: {len(functions_found)}개')
    for length, rel, line, name in sorted(functions_found, key=lambda f: (-f[0], f[1], f[2])):
        print(f'  {length:5}  {rel}:{line}  {name}')


SELF_TEST_SOURCE = '''namespace n
{
class A
{
  public:
    A() : first_{1}, second_{2}
    {
%(body)s    }
    void Short() const { Run(); }
    int first_{}, second_{};
};
const int table[] = {
%(rows)s};
void A::Long(int value)
{
%(body)s}
} // namespace n
'''


def self_test():
    def source(body_lines, rows):
        return SELF_TEST_SOURCE % {'body': '    Run();\n' * body_lines, 'rows': '    1,\n' * rows}

    failures = []
    limit = measure(source(FUNCTION_LINES - 2, 100))  # exactly 80 lines: not over
    if limit[1]:
        failures.append(f'functions of {FUNCTION_LINES} lines were listed: {limit[1]}')
    over = measure(source(FUNCTION_LINES - 1, FILE_LINES))
    found = [(name, length) for name, _, length in over[1]]
    if found != [('A', FUNCTION_LINES + 1), ('A::Long', FUNCTION_LINES + 1)] or over[0] <= FILE_LINES:
        failures.append(f'expected the constructor, A::Long and a long file, got {over}')
    grew = grown(over, measure(source(FUNCTION_LINES, FILE_LINES)))
    if not grew[0] or len(grew[1]) != 2:
        failures.append(f'growth was not listed: {grew}')
    if grown(over, over) != (False, []):
        failures.append(f'unchanged code was listed as grown: {grown(over, over)}')
    if len(grown((0, []), over)[1]) != 2:
        failures.append('a new file lists nothing')
    for message in failures:
        print('SELF-TEST FAIL', message)
    if failures:
        return 1
    print('self-test passed')
    return 0


def main(argv):
    try:  # a console without Korean glyphs must not stop the list
        sys.stdout.reconfigure(errors='replace')
    except AttributeError:
        pass
    if '--self-test' in argv:
        return self_test()
    config = style.load_json(style.CONFIG_PATH, None)
    if config is None:
        print(f'style-config.json이 없습니다: {style.CONFIG_PATH}')
        return 2
    base = None
    if '--changed' in argv:
        index = argv.index('--changed')
        requested = argv[index + 1] if index + 1 < len(argv) else 'origin/main'
        merge_base = git('merge-base', requested, 'HEAD')
        if merge_base.returncode != 0:
            print(merge_base.stderr.strip())
            return 2
        base = merge_base.stdout.strip()
        names = style.changed_files(config, requested)
    else:
        names = style.source_files(config)
    files, found = [], []
    for rel in sorted(names):
        length, large = measure(read(rel))
        file_listed = length > FILE_LINES
        if base:
            file_listed, large = grown(measure_at(base, rel), (length, large))
        if file_listed:
            files.append((length, rel))
        found += [(size, rel, line, name) for name, line, size in large]
    report(files, found)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
