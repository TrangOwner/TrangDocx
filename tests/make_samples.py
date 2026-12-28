import os, subprocess, docx
from docx.shared import Pt, Cm, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_BREAK
os.makedirs('/tmp/compat', exist_ok=True)
d = docx.Document()
d.add_heading('Chương 1', 1)
p = d.add_paragraph(); r = p.add_run('Chữ đậm '); r.bold = True; p.add_run(' '); r = p.add_run('màu đỏ'); r.font.color.rgb = RGBColor(255,0,0); r.font.size = Pt(16)
p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
d.add_paragraph('gạch đầu dòng', style='List Bullet')
d.add_paragraph('số một', style='List Number')
t = d.add_table(rows=2, cols=2, style='Table Grid'); t.cell(0,0).text='a'; t.cell(1,1).text='d'
d.add_paragraph().add_run().add_break(WD_BREAK.PAGE)
d.add_paragraph('trang hai')
d.sections[0].header.paragraphs[0].text = 'đầu trang gốc'
d.save('/tmp/compat/py.docx')
m = docx.Document(); t = m.add_table(rows=2, cols=2); t.cell(0,0).merge(t.cell(0,1)).text = 'gộp'; m.save('/tmp/compat/merged.docx')
# bản do LibreOffice lưu lại (tv_view.docx do bài test screenshots tạo ra)
if os.path.exists('/tmp/tv_view.docx'):
    subprocess.run(['soffice', '--headless', '--convert-to', 'docx:MS Word 2007 XML', '--outdir', '/tmp/compat/lo', '/tmp/tv_view.docx'], check=True)
