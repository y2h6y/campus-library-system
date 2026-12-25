# -*- coding: utf-8 -*-
"""把 content.py 中的内容填入报告模板（保留封面、目录域、分节符、标题编号与样式）。
用法：python build.py <模板.docx> <输出.docx>
模板需先由 Word 把“报告模板.doc”另存为 docx；输出后需在 Word 中“更新整个目录”。"""
import copy
import os
import sys

import docx
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import content as K  # noqa: E402

SRC, OUT = sys.argv[1], sys.argv[2]
CLASS_NAME = os.environ.get('REPORT_CLASS', '软件23-6')
d = docx.Document(SRC)
P = d.paragraphs


# ---------------- 正文格式（课程要求） ----------------
# 正文：宋体小四；数字与英文 Times New Roman；首行缩进 2 个汉字；单倍行距；段前段后 0 磅
def enforce_body_style(style):
    pPr = style.element.get_or_add_pPr()
    for tag in ('w:spacing', 'w:ind'):
        old = pPr.find(qn(tag))
        if old is not None:
            pPr.remove(old)
    sp = OxmlElement('w:spacing')
    sp.set(qn('w:before'), '0'); sp.set(qn('w:beforeLines'), '0')
    sp.set(qn('w:after'), '0'); sp.set(qn('w:afterLines'), '0')
    sp.set(qn('w:line'), '240'); sp.set(qn('w:lineRule'), 'auto')
    ind = OxmlElement('w:ind')
    ind.set(qn('w:firstLineChars'), '200'); ind.set(qn('w:firstLine'), '480')
    pPr.append(sp); pPr.append(ind)
    rPr = style.element.get_or_add_rPr()
    rf = rPr.find(qn('w:rFonts'))
    if rf is None:
        rf = OxmlElement('w:rFonts'); rPr.insert(0, rf)
    for k, v in (('w:ascii', 'Times New Roman'), ('w:hAnsi', 'Times New Roman'),
                 ('w:cs', 'Times New Roman'), ('w:eastAsia', '宋体')):
        rf.set(qn(k), v)
    for tag in ('w:sz', 'w:szCs'):
        el = rPr.find(qn(tag))
        if el is None:
            el = OxmlElement(tag); rPr.append(el)
        el.set(qn('w:val'), '24')   # 小四 = 12 磅


enforce_body_style(d.styles['正文首行缩进'])

# 图题、表题：五号、居中，前后各 3 磅
cap = d.styles['Caption']
cap.paragraph_format.space_before = Pt(3)
cap.paragraph_format.space_after = Pt(3)


def find(style, text, start=0):
    for i in range(start, len(P)):
        if P[i].style.name == style and P[i].text.strip() == text:
            return i
    raise SystemExit(f'找不到段落：{style} {text}')


def has_sect(p):
    return p._p.pPr is not None and p._p.pPr.sectPr is not None


# ---------------- 封面 ----------------
def set_after_colon(p, value):
    runs = p.runs
    k = next(i for i, r in enumerate(runs) if '：' in r.text)
    tail = [r for r in runs[k + 1:] if r.text.strip()]
    tail[0].text = value
    for r in tail[1:]:
        r.text = ''


for p in P[:28]:
    t = p.text.replace(' ', '')
    if t.startswith('题目：'):
        set_after_colon(p, '校园图书借阅管理系统')
    elif t.startswith('班级：'):
        set_after_colon(p, CLASS_NAME)
    elif t.startswith('学号：'):
        set_after_colon(p, '2304060626')
    elif t.startswith('姓名：'):
        set_after_colon(p, '袁野航')
    elif p.text.strip() == '2026年11月':
        p.runs[4].text = '12'

# ---------------- 正文：删除示例内容 ----------------
i_start = find('Heading 1', '绪论')
i_end = next(i for i in range(i_start, len(P)) if has_sect(P[i]))
body = d.element.body
start_el, end_el = P[i_start]._p, P[i_end]._p
el = start_el
while el is not end_el:
    nxt = el.getnext()
    body.remove(el)
    el = nxt
cursor = end_el


def place(el):
    cursor.addprevious(el)


def para(style=None, text='', center=False):
    p = d.add_paragraph(style=style)
    place(p._p)
    if text:
        p.add_run(text)
    if center:
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.first_line_indent = Cm(0)
        ind = p._p.get_or_add_pPr().find(qn('w:ind'))
        if ind is None:
            ind = OxmlElement('w:ind')
            p._p.get_or_add_pPr().append(ind)
        ind.set(qn('w:firstLineChars'), '0')
        ind.set(qn('w:firstLine'), '0')
    return p


def set_cell_border(cell, **kw):
    tcPr = cell._tc.get_or_add_tcPr()
    b = tcPr.find(qn('w:tcBorders'))
    if b is None:
        b = OxmlElement('w:tcBorders')
        tcPr.append(b)
    for edge, (val, sz) in kw.items():
        e = OxmlElement(f'w:{edge}')
        e.set(qn('w:val'), val)
        e.set(qn('w:sz'), str(sz))
        e.set(qn('w:space'), '0')
        e.set(qn('w:color'), '000000')
        b.append(e)


def table(caption, head, rows, widths, left):
    cap = para('Caption', caption)
    cap.paragraph_format.keep_with_next = True
    t = d.add_table(rows=1 + len(rows), cols=len(head))
    place(t._tbl)
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    lay = OxmlElement('w:tblLayout'); lay.set(qn('w:type'), 'fixed'); t._tbl.tblPr.append(lay)
    widths = widths or [16.2 / len(head)] * len(head)
    data = [head] + rows
    for ri, row in enumerate(data):
        for ci, val in enumerate(row):
            cell = t.cell(ri, ci)
            cell.width = Cm(widths[ci])
            cp = cell.paragraphs[0]
            cp.style = d.styles['Normal']
            cp.paragraph_format.first_line_indent = Cm(0)
            cp.paragraph_format.space_before = Pt(0.5)
            cp.paragraph_format.space_after = Pt(0.5)
            cp.paragraph_format.line_spacing = 1.0
            cp.alignment = WD_ALIGN_PARAGRAPH.LEFT if (ri > 0 and ci in left) else WD_ALIGN_PARAGRAPH.CENTER
            r = cp.add_run(str(val))
            r.font.size = Pt(10.5)
            if ri == 0:
                r.bold = True
            # 三线表：顶线、底线 1.5 磅，表头下线 0.75 磅
            edges = {'left': ('nil', 0), 'right': ('nil', 0)}
            if ri == 0:
                edges.update(top=('single', 12), bottom=('single', 6))
            elif ri == len(data) - 1:
                edges.update(top=('nil', 0), bottom=('single', 12))
            else:
                edges.update(top=('nil', 0), bottom=('nil', 0))
            set_cell_border(cell, **edges)
        trPr = t.rows[ri]._tr.get_or_add_trPr()
        if ri == 0:
            trPr.append(OxmlElement('w:tblHeader'))
        trPr.append(OxmlElement('w:cantSplit'))
    return t


def figure(path, width, caption):
    p = para('Normal', center=True)
    p.paragraph_format.keep_with_next = True
    p.paragraph_format.space_before = Pt(6)
    p.add_run().add_picture(path, width=Cm(width))
    para('Caption', caption)


def code_block(text):
    t = d.add_table(rows=1, cols=1)
    place(t._tbl)
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    cell = t.cell(0, 0)
    cell.width = Cm(16.0)
    set_cell_border(cell, top=('single', 4), bottom=('single', 4), left=('single', 4), right=('single', 4))
    shd = OxmlElement('w:shd'); shd.set(qn('w:val'), 'clear'); shd.set(qn('w:color'), 'auto'); shd.set(qn('w:fill'), 'F5F5F5')
    cell._tc.get_or_add_tcPr().append(shd)
    first = True
    for line in text.split('\n'):
        cp = cell.paragraphs[0] if first else cell.add_paragraph()
        first = False
        cp.style = d.styles['源代码']
        cp.paragraph_format.line_spacing = Pt(13)
        cp.paragraph_format.space_after = Pt(0)
        r = cp.add_run(line if line else ' ')
        r.bold = False
        r.font.size = Pt(8.5)
        r._r.get_or_add_rPr().get_or_add_rFonts().set(qn('w:eastAsia'), '宋体')


STY = {'h1': 'Heading 1', 'h2': 'Heading 2', 'h3': 'Heading 3', 'h4': 'Heading 4'}
for idx, item in enumerate(K.C):
    kind = item[0]
    if kind in STY:
        para(STY[kind], item[1])
    elif kind == 'p':
        bp = para('正文首行缩进', item[1])
        # “如图/表X所示”的引用句与紧随其后的图表排在同一页
        if idx + 1 < len(K.C) and K.C[idx + 1][0] in ('fig', 'tbl'):
            bp.paragraph_format.keep_with_next = True
    elif kind == 'fig':
        figure(item[1], item[2], item[3])
    elif kind == 'tbl':
        table(*item[1:])
    elif kind == 'code':
        code_block(item[1])

# ---------------- 结论 ----------------
P = d.paragraphs
i_c = find('Title', '结论')
i_r = find('Title', '参考文献', i_c)
for p in P[i_c + 1:i_r]:
    p._p.getparent().remove(p._p)
cursor = P[i_r]._p
for t in K.CONCLUSION:
    para('正文首行缩进', t)

# ---------------- 参考文献 ----------------
P = d.paragraphs
i_r = find('Title', '参考文献')
ref_tpl = copy.deepcopy(P[i_r + 1]._p.pPr)
for p in P[i_r + 1:]:
    p._p.getparent().remove(p._p)
for t in K.REFS:
    p = d.add_paragraph()
    p._p.insert(0, copy.deepcopy(ref_tpl))
    r = p.add_run(t)
    r.font.size = Pt(12)
    rf = r._r.get_or_add_rPr().get_or_add_rFonts()
    rf.set(qn('w:ascii'), 'Times New Roman'); rf.set(qn('w:hAnsi'), 'Times New Roman'); rf.set(qn('w:eastAsia'), '宋体')

# 清除模板中的红色提示语（只删文字，保留目录域标记与分节符）
for p in d.paragraphs:
    if p.style.name.startswith('灯泡注释'):
        for r in list(p._p.findall(qn('w:r'))):
            if r.find(qn('w:fldChar')) is None and r.find(qn('w:instrText')) is None:
                p._p.remove(r)
d.save(OUT)
print('saved', OUT)
