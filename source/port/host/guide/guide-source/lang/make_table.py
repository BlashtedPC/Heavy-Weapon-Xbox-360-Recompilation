"""guide_lang.tsv -> guide_lang_table.inc and guide_lang_codes.inc. The header row names the languages."""
from pathlib import Path

here = Path(__file__).resolve().parent
lines = (here / 'guide_lang.tsv').read_text(encoding='utf-8').splitlines()
codes = lines[0].split('\t')
assert codes[0] == 'en' and len(set(codes)) == len(codes), codes


def holes(text):
    return text.count('{}') + text.count('{#}')


seen, out, bad = set(), [], []
for number, line in enumerate(lines[1:], 2):
    if not line:
        continue
    cells = line.split('\t')
    if len(cells) != len(codes) or not all(cells) or any(holes(c) != holes(cells[0]) for c in cells):
        bad.append((number, line[:60]))
        continue
    if cells[0] in seen:
        continue
    seen.add(cells[0])
    out.append('  {{' + ', '.join('"' + c.replace('\\', '\\\\').replace('"', '\\"') + '"' for c in cells) + '}},')
if bad:
    raise SystemExit('bad rows: %r' % bad)
(here / 'guide_lang_table.inc').write_text('\n'.join(out) + '\n', encoding='utf-8', newline='\n')
(here / 'guide_lang_codes.inc').write_text(
    'inline constexpr std::array<std::string_view, %d> kCodes{%s};\n' % (len(codes), ', '.join('"%s"' % c for c in codes)),
    encoding='utf-8', newline='\n')
print(len(out), 'strings,', len(codes), 'languages')
