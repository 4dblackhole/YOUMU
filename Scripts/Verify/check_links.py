import re, os, sys, subprocess, urllib.parse
# Markdown의 상대 링크와 제목 앵커, 그리고 Decisions.md의 하위 ID(예: ARC-02.3)와 그 인용을 검사합니다.
# 인자가 없으면 저장소가 추적하는 md 전부(Dependencies 제외)를 봅니다.
# 사용: python Scripts/Verify/check_links.py [file.md ...]   깨진 링크가 있으면 종료 코드 1
def anchors(path):
    out = set()
    for line in open(path, encoding='utf-8-sig'):
        m = re.match(r'^(#{1,6})\s+(.*?)\s*$', line)
        if m:
            t = m.group(2)
            t = re.sub(r'`', '', t)
            a = ''.join(c for c in t.lower() if c.isalnum() or c in ' -_' or ord(c) > 127 and c not in '·—–→().,:/~×')
            a = a.replace(' ', '-')
            out.add(a)
    return out
DECISIONS = ['Docs/Design/Decisions.md', 'Dependencies/PhantomCore/Docs/Decisions.md']  # Client, 엔진(서브모듈)
# Decisions.md(Client·엔진)의 하위 ID. 항목 줄은 `- **ID.n**`, 표 줄은 `| ID.n |`로 시작한다. 정의가 틀리면 (이유, 줄) 목록을 돌려준다.
def decision_ids(path):
    ids, errors, section = set(), [], None
    for no, line in enumerate(open(path, encoding='utf-8-sig'), start=1):
        head = re.match(r'^#{2,3} ([A-Z]+-\d+) ', line)
        if head:
            section = head.group(1)
        sub = re.match(r'^(?:- \*\*|\| |\*\*)([A-Z]+-\d+\.\d+)(?:\*\*| \|)', line)
        if sub:
            if sub.group(1) in ids: errors.append(('DUPLICATE SUBID', no, sub.group(1)))
            if not sub.group(1).startswith(section + '.'): errors.append(('SUBID IN WRONG SECTION', no, sub.group(1)))
            ids.add(sub.group(1))
        elif line.startswith('- ') and section and section != 'PLAN-01':
            errors.append(('BULLET WITHOUT SUBID', no, line.strip()[:40]))
    return ids, errors
files = sys.argv[1:]
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if not files:
    os.chdir(root)
    listed = subprocess.run(['git', 'ls-files', '-z', '*.md'], capture_output=True).stdout.decode('utf-8').split('\0')
    files = [f for f in listed if f and not f.startswith('Dependencies/')]
bad = 0
subids = set()
for decisions in DECISIONS:
    if not os.path.exists(os.path.join(root, decisions)):
        continue
    ids, errors = decision_ids(os.path.join(root, decisions))
    subids |= ids
    for kind, no, what in errors:
        print(kind, decisions, no, what); bad += 1
idprefix = {s.split('.')[0] for s in subids}
for md in files:
    text = open(md, encoding='utf-8-sig').read()
    for m in re.finditer(r'\b([A-Z]+-\d+)\.(\d+)\b', text):
        if m.group(1) in idprefix and m.group(0) not in subids:
            print('MISSING SUBID', md, m.group(0)); bad += 1
    for m in re.finditer(r'\[[^\]]*\]\(([^)\s]+)\)', text):
        link = m.group(1).strip('<>')
        if link.startswith(('http://', 'https://', 'mailto:')):
            continue
        target, _, frag = link.partition('#')
        target = urllib.parse.unquote(target)
        path = md if not target else os.path.normpath(os.path.join(os.path.dirname(md), target))
        if not os.path.exists(path):
            print('MISSING FILE', md, link); bad += 1; continue
        if frag and path.endswith('.md'):
            frag = urllib.parse.unquote(frag)
            if frag not in anchors(path):
                print('MISSING ANCHOR', md, link); bad += 1
print('bad links:', bad)
sys.exit(1 if bad else 0)
