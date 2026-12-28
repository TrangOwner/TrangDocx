# Sinh icons/c/: icon màu cho ribbon. Nguồn: bộ Fluent Color (MIT, Microsoft);
# nút nào bộ màu không có thì ghép hai lớp Fluent (đặc nhạt + viền đậm) theo màu nhóm.
#   python3 tools_coloricons.py <icons.json của @iconify-json/fluent-color> <thư mục icons của @fluentui/svg-icons> <map.py>
import json, os, re, sys
col = json.load(open(sys.argv[1]))
src = sys.argv[2]
exec(open(sys.argv[3]).read())
# nút -> tên trong bộ màu
C = dict(paste='clipboard-text-edit', brush='paint-brush', picture='image', table='table', chart='data-bar-vertical-ascending', smartart='org',
    screenshot='camera', video='video', link='link', bookmark='bookmark', crossref='link-multiple', comment='comment', newc='chat-add', date='calendar',
    symbol='number-symbol-square', addins='puzzle-piece', editor='text-edit-style', spell='text-edit-style', mail='mail', mailmerge='mail-multiple',
    envelope='mail', recipients='people', editlist='person-edit', new='document-add', open='document-folder', pdf='document-text', share='share-android',
    help='question-circle', info='question-circle', gear='settings', themes='design-ideas', toc='text-bullet-list-square', globe='globe', language='globe',
    translate='globe', weblayout='globe', lock='lock-closed', restrict='lock-shield', accept='checkmark-circle', reject='dismiss-circle', trackchg='document-edit',
    pencil='edit', mic='mic', preview='search-sparkle', book='book-open', readmode='book-open', cite='book-open', biblio='book-contacts',
    sources='book-database', signature='document-edit', quickparts='apps-list', check='clipboard-task', wordcount='data-trending', replace='arrow-sync',
    field='arrow-sync', mark='flag', nextc='comment-multiple', prevc='comment-multiple', printlayout='document', doc100='document', onepage='document',
    cover='book-star', blank='document', cross='dismiss-circle', position='apps', lightbulb='lightbulb', greeting='people-chat', finish='send')
def ring(name, size):
    have = sorted(int(m.group(1)) for n in col['icons'] if (m := re.fullmatch(re.escape(name) + r'-(\d+)', n)))
    if not have: return None
    pick = min(have, key=lambda s: (abs(s - size), s))
    v = col['icons'][f'{name}-{pick}']
    w, h = v.get('width', col.get('width', 16)), v.get('height', col.get('height', 16))
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}">{v["body"]}</svg>'
# màu nhóm cho icon ghép: (nền nhạt, viền)
BLUE, GREEN, ORANGE, PURPLE, RED, TEAL = ('#b9dcfb', '#1464ad'), ('#bfe8cc', '#1c7a46'), ('#ffdca8', '#b25e00'), ('#e3d0f7', '#6b3fa0'), ('#ffc9cb', '#b4262a'), ('#bdeaea', '#0f6c70')
GROUP = {}
for c, ks in ((GREEN, 'rowadd coladd merge split tablesel labels columns'), (RED, 'tabledel rowdel coldel cut'), (ORANGE, 'shapes icons brush note endnote caption format folder open save saveas clear hl'),
              (PURPLE, 'equation effects wordart textbox draw_text inkshape inkmath canvas colors watermark pagecolor shade dropcap'), (TEAL, 'header footer pagenum break section margins orientation size pageborder wrap forward backward align group rotate pane nav ruler zoom window focus')):
    for k in ks.split(): GROUP[k] = c
# chữ và căn lề giữ màu đen như Word
PLAIN = set('B I U S sub sup grow shrink case color left center right justify bullets numbers indent outdent spacing sort marks multilevel linenum hyphen undo redo launcher border keyboard'.split())
def body(path):
    return re.search(r'<svg[^>]*>(.*)</svg>', open(path).read(), re.S).group(1)
os.makedirs('icons/c', exist_ok=True)
files, ncol, ntint = [], 0, 0
for kind, names in M.items():
    for tag, size in (('s', 20), ('l', 32)):
        svg = ring(C[kind], size) if kind in C else None
        if svg: ncol += 1
        elif kind in PLAIN: continue
        else:
            reg = f'icons/{kind}_{tag}.svg'
            if not os.path.exists(reg): continue
            fill = None
            for name in names.split(','):
                base = f'{src}/{name}_'
                sz = re.search(r'viewBox="0 0 (\d+)', open(reg).read()).group(1)
                if os.path.exists(f'{base}{sz}_filled.svg'): fill = f'{base}{sz}_filled.svg'; break
            light, dark = GROUP.get(kind, BLUE)
            head = re.search(r'<svg[^>]*viewBox="[^"]*"', open(reg).read()).group(0)
            vb = re.search(r'viewBox="[^"]*"', head).group(0)
            svg = f'<svg xmlns="http://www.w3.org/2000/svg" {vb}>' + (f'<g fill="{light}">{body(fill)}</g>' if fill else '') + f'<g fill="{dark}">{body(reg)}</g></svg>'
            ntint += 1
        open(f'icons/c/{kind}_{tag}.svg', 'w').write(svg); files.append(f'c/{kind}_{tag}.svg')
q = open('icons/icons.qrc').read()
q = re.sub(r'<file>c/[^<]*</file>\n', '', q)
open('icons/icons.qrc', 'w').write(q.replace('</qresource>', ''.join(f'<file>{f}</file>\n' for f in files) + '</qresource>'))
print('màu', ncol, 'ghép', ntint)
