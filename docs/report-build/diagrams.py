# -*- coding: utf-8 -*-
"""报告配图生成：用例图、体系结构图、功能结构图、E-R 图、事务流程图、性能对比图。
用法：python diagrams.py <输出目录>     （依赖 matplotlib；字体使用 macOS 自带的 Hiragino Sans GB）"""
import json
import os
import sys

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib import font_manager as fm
from matplotlib.patches import Ellipse, FancyBboxPatch, Polygon, Rectangle

FONT = '/System/Library/Fonts/Hiragino Sans GB.ttc'
fm.fontManager.addfont(FONT)
plt.rcParams['font.family'] = fm.FontProperties(fname=FONT).get_name()
plt.rcParams['axes.unicode_minus'] = False

OUT = sys.argv[1].rstrip('/') + '/'
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
INK = '#222222'


def canvas(w, h):
    fig = plt.figure(figsize=(w, h), dpi=200)
    ax = fig.add_axes([0, 0, 1, 1]); ax.set_xlim(0, w); ax.set_ylim(0, h); ax.axis('off')
    return fig, ax


def save(fig, name):
    fig.savefig(OUT + name, dpi=200, facecolor='white'); plt.close(fig)


def arrow(ax, x1, y1, x2, y2, style='-|>', ls='-', lw=1.1, text=None, tx=0, ty=0.12):
    ax.annotate('', xy=(x2, y2), xytext=(x1, y1),
                arrowprops=dict(arrowstyle=style, lw=lw, color=INK, linestyle=ls, shrinkA=0, shrinkB=0))
    if text:
        ax.text((x1 + x2) / 2 + tx, (y1 + y2) / 2 + ty, text, ha='center', va='center', fontsize=8, color=INK,
                bbox=dict(fc='white', ec='none', pad=0.5))


def box(ax, x, y, w, h, text, fs=10, fc='white', round_=False, bold=False):
    if round_:
        p = FancyBboxPatch((x - w / 2, y - h / 2), w, h, boxstyle='round,pad=0,rounding_size=%f' % (h / 2), fc=fc, ec=INK, lw=1.1)
    else:
        p = Rectangle((x - w / 2, y - h / 2), w, h, fc=fc, ec=INK, lw=1.1)
    ax.add_patch(p)
    ax.text(x, y, text, ha='center', va='center', fontsize=fs, color=INK, weight='bold' if bold else 'normal', linespacing=1.4)


def diamond(ax, x, y, w, h, text, fs=9):
    ax.add_patch(Polygon([(x - w / 2, y), (x, y + h / 2), (x + w / 2, y), (x, y - h / 2)], closed=True, fc='white', ec=INK, lw=1.1))
    ax.text(x, y, text, ha='center', va='center', fontsize=fs, color=INK, linespacing=1.3)


def actor(ax, x, y, label):
    ax.add_patch(plt.Circle((x, y + 0.75), 0.17, fc='white', ec=INK, lw=1.2))
    ax.plot([x, x], [y + 0.58, y + 0.05], color=INK, lw=1.2)
    ax.plot([x - 0.3, x + 0.3], [y + 0.4, y + 0.4], color=INK, lw=1.2)
    ax.plot([x, x - 0.25], [y + 0.05, y - 0.35], color=INK, lw=1.2)
    ax.plot([x, x + 0.25], [y + 0.05, y - 0.35], color=INK, lw=1.2)
    ax.text(x, y - 0.6, label, ha='center', va='center', fontsize=10, color=INK)


# ---------------- 用例图 ----------------
def usecase(name, title, cases, inc=(), actors=('管理员',), reader_cases=(), height=None):
    """cases: 主用例；inc: (被包含用例, 来源用例下标, 关系)；
    actors: 参与者；reader_cases: 读者也能参与的用例下标（读者参与者连线）。"""
    n = len(cases)
    h = height or max(3.6, 0.9 * n + 1.3)
    w = 9.6 if inc else 7.4
    fig, ax = canvas(w, h)
    ax.add_patch(Rectangle((2.3, 0.25), w - 2.55, h - 0.5, fc='none', ec=INK, lw=1.1))
    ax.text((2.3 + w - 0.25) / 2, h - 0.5, title, ha='center', va='center', fontsize=10.5, weight='bold', color=INK)
    top, bot = h - 1.2, 0.75
    ys = [top - i * (top - bot) / max(n - 1, 1) for i in range(n)] if n > 1 else [h / 2 - 0.3]
    cx = 4.15
    for label, y in zip(cases, ys):
        ax.add_patch(Ellipse((cx, y), 2.75, 0.6, fc='white', ec=INK, lw=1.1))
        ax.text(cx, y, label, ha='center', va='center', fontsize=9.5, color=INK)
    if len(actors) == 1:
        ay = h / 2 - 0.25
        actor(ax, 1.0, ay, actors[0])
        for y in ys:
            ax.plot([1.35, cx - 1.38], [ay + 0.35, y], color=INK, lw=1.0)
    else:
        ya = h * 0.68; yb = h * 0.28
        actor(ax, 1.0, ya, actors[0])
        actor(ax, 1.0, yb, actors[1])
        for i, y in enumerate(ys):
            if i not in reader_cases:           # 管理员专属用例
                ax.plot([1.35, cx - 1.38], [ya + 0.35, y], color=INK, lw=1.0)
            else:                               # 管理员与读者都参与
                ax.plot([1.35, cx - 1.38], [ya + 0.35, y], color=INK, lw=1.0)
                ax.plot([1.35, cx - 1.38], [yb + 0.35, y], color=INK, lw=1.0)
    # 同一条用例有多个 include 时上下错开，避免椭圆重叠
    per_case = {}
    for label, i, kind in inc:
        per_case.setdefault(i, []).append((label, kind))
    placed = []
    for i, items in per_case.items():
        for k, (label, kind) in enumerate(items):
            y = ys[i] + (k - (len(items) - 1) / 2) * 0.68
            placed.append((label, y, kind))
    for label, y, kind in placed:
        ix = 7.6
        ax.add_patch(Ellipse((ix, y), 3.0, 0.6, fc='white', ec=INK, lw=1.1))
        ax.text(ix, y, label, ha='center', va='center', fontsize=9, color=INK)
        arrow(ax, cx + 1.38, y, ix - 1.5, y, style='-|>', ls='--', lw=0.9, text='<<%s>>' % kind, ty=0.16)
    save(fig, name)


usecase('uc-auth.png', '登录与账号管理',
        ['登录系统', '修改本人密码', '退出登录', '重置读者密码', '登记读者时创建账号'],
        inc=[('校验账号与密码哈希', 0, 'include'), ('校验原密码与新密码规则', 1, 'include'),
             ('恢复为初始密码 123456', 3, 'include')],
        actors=('管理员', '读者'), reader_cases=(0, 1, 2), height=5.6)
usecase('uc-book.png', '图书管理',
        ['新增图书', '修改图书信息', '删除图书', '检索图书', '仅显示可借图书', '自助借阅所选图书', '预约所选图书'],
        inc=[('校验ISBN唯一与册数合法', 0, 'include'), ('校验修改后库存合法', 1, 'include'),
             ('校验无未归还记录', 2, 'include')],
        actors=('管理员', '读者'), reader_cases=(3, 4, 5, 6), height=7.4)
usecase('uc-reader.png', '读者管理', ['登记读者', '修改读者信息', '冻结/解冻读者', '删除读者', '检索读者'],
        inc=[('校验读者证号唯一并创建账号', 0, 'include'), ('同步修改登录名', 1, 'include'),
             ('校验无未归还记录', 3, 'include')])
usecase('uc-loan.png', '借阅归还', ['代读者借阅登记', '查看在借清单', '归还登记', '自助借阅'],
        inc=[('校验读者状态与库存', 0, 'include'), ('核验未归还记录', 2, 'include')],
        actors=('管理员', '读者'), reader_cases=(3,), height=5.4)
usecase('uc-reserve.png', '预约管理',
        ['提交预约', '查看我的预约', '取消本人预约', '确认借出', '取消读者预约'],
        inc=[('校验未借未还且无重复预约', 0, 'include'), ('有效期 3 天，过期自动失效', 0, 'include'),
             ('走标准借阅事务并扣库存', 3, 'include')],
        actors=('管理员', '读者'), reader_cases=(0, 1, 2), height=7.6)
usecase('uc-query.png', '条件查询与个人记录',
        ['图书多条件组合查询', '读者借阅历史查询', '查看本人借阅与逾期提醒', '查看本人预约状态'],
        actors=('管理员', '读者'), reader_cases=(0, 2, 3), height=5.2)
usecase('uc-stats.png', '统计分析', ['查看馆藏概况', '查看分类分布', '查看借阅热门图书', '查看逾期清单'])

# ---------------- 体系结构图 ----------------
fig, ax = canvas(9, 6.9)
layers = [
    (5.9, '界面层（Qt 6 Widgets）', 'LoginDialog ─ MainWindow（按角色显示标签页）\n管理员：图书/读者/借阅归还/条件查询/统计/预约管理　读者：图书查询/我的借阅/我的预约\n不直接执行 SQL、不改写库存', '#eef4fc'),
    (4.15, '业务逻辑层（LibraryService）', '登录与会话 · 角色权限校验（读者只能为自己借阅、预约）\n借阅资格校验 · 库存校验 · 重复借还拦截 · 预约规则 · 删除保护\n事务编排：BEGIN → 条件更新 → 写记录 → 消预约 → COMMIT / ROLLBACK', '#fdf1eb'),
    (2.4, '数据访问层（Repository）', 'Book / Reader / Loan / Stats / Reservation / User Repository · Database\n全部参数化 SQL；密码 PBKDF2 哈希；连接与 PRAGMA 管理；建表与约束', '#eaf7f1'),
]
for y, t, d, c in layers:
    ax.add_patch(Rectangle((0.5, y - 0.72), 8.0, 1.44, fc=c, ec=INK, lw=1.1))
    ax.text(4.5, y + 0.45, t, ha='center', va='center', fontsize=11, weight='bold', color=INK)
    ax.text(4.5, y - 0.12, d, ha='center', va='center', fontsize=8.2, color=INK, linespacing=1.55)
ax.add_patch(Rectangle((1.7, 0.2), 5.6, 0.8, fc='#f3f3f1', ec=INK, lw=1.1))
ax.text(4.5, 0.6, 'SQLite（books · readers · loans · reservations · users）', ha='center', va='center', fontsize=9.2, color=INK)
for y1, y2, t in [(5.18, 4.87, '调用 LibraryService 接口'), (3.43, 3.12, '调用 Repository 方法'), (1.68, 1.0, 'Qt SQL（QSQLITE 驱动）')]:
    arrow(ax, 4.5, y1, 4.5, y2)
    ax.text(4.65, (y1 + y2) / 2, t, ha='left', va='center', fontsize=8.2, color='#444')
save(fig, 'arch.png')

# ---------------- 功能结构图 ----------------
fig, ax = canvas(14.6, 5.2)
box(ax, 7.3, 4.6, 3.6, 0.6, '校园图书借阅管理系统', fs=11, bold=True)
mods = [('登录与账号', ['登录', '修改密码', '重置密码', '退出登录']),
        ('图书管理', ['新增图书', '修改图书', '删除图书', '图书检索']),
        ('读者管理', ['登记读者', '修改读者', '删除读者', '读者检索']),
        ('借阅归还', ['代读者借阅', '自助借阅', '在借清单', '归还登记']),
        ('预约管理', ['提交预约', '我的预约', '取消预约', '确认借出']),
        ('条件查询', ['组合查询', '借阅历史']),
        ('统计分析', ['馆藏概况', '分类分布', '热门图书', '逾期清单'])]
xs = [1.15 + i * 2.05 for i in range(7)]
ax.plot([xs[0], xs[-1]], [3.85, 3.85], color=INK, lw=1.1)
ax.plot([7.3, 7.3], [4.3, 3.85], color=INK, lw=1.1)
for x, (m, subs) in zip(xs, mods):
    ax.plot([x, x], [3.85, 3.55], color=INK, lw=1.1)
    box(ax, x, 3.25, 1.6, 0.6, m, fs=10)
    k = len(subs); sw = 0.42
    sx = [x - (k - 1) * sw / 2 + j * sw for j in range(k)]
    ax.plot([sx[0], sx[-1]], [2.7, 2.7], color=INK, lw=1.0)
    ax.plot([x, x], [2.95, 2.7], color=INK, lw=1.0)
    for s, t in zip(sx, subs):
        ax.plot([s, s], [2.7, 2.5], color=INK, lw=1.0)
        ax.add_patch(Rectangle((s - 0.17, 0.35), 0.34, 2.15, fc='white', ec=INK, lw=1.0))
        ax.text(s, 1.42, '\n'.join(t), ha='center', va='center', fontsize=8.8, color=INK, linespacing=1.15)
save(fig, 'func.png')

# ---------------- E-R 图 ----------------
fig, ax = canvas(12.4, 7.6)
def attr(x, y, t, key=False, ex=None, ey=None, w=1.45):
    ax.add_patch(Ellipse((x, y), w, 0.48, fc='white', ec=INK, lw=0.9))
    ax.text(x, y, t, ha='center', va='center', fontsize=7.8, color=INK)
    if key: ax.plot([x - w * 0.26, x + w * 0.26], [y - 0.13, y - 0.13], color=INK, lw=0.8)
    if ex is not None: ax.plot([x, ex], [y, ey], color=INK, lw=0.8, zorder=0)
EB, ER, EL, EV, EU = (2.0, 4.6), (10.2, 4.6), (6.1, 4.6), (6.1, 1.75), (10.2, 1.55)
box(ax, *EB, 1.4, 0.6, '图书', fs=11, bold=True)
box(ax, *ER, 1.4, 0.6, '读者', fs=11, bold=True)
diamond(ax, *EL, 1.7, 0.95, '借阅', fs=10.5)
ax.plot([EB[0] + 0.7, EL[0] - 0.85], [4.6, 4.6], color=INK, lw=1.1); ax.text(3.4, 4.78, 'n', fontsize=10, color=INK)
ax.plot([EL[0] + 0.85, ER[0] - 0.7], [4.6, 4.6], color=INK, lw=1.1); ax.text(8.8, 4.78, 'm', fontsize=10, color=INK)
for (x, y, t, k) in [(0.8, 6.8, 'id', True), (2.0, 7.1, 'ISBN', False), (3.2, 6.8, '题名', False), (0.9, 5.75, '作者', False),
                     (0.9, 3.4, '出版社', False), (0.8, 2.35, '分类', False), (2.0, 2.0, '总册数', False), (3.25, 2.35, '可借册数', False), (3.6, 3.75, '入库时间', False)]:
    attr(x, y, t, k, *EB)
for (x, y, t, k) in [(9.0, 6.8, 'id', True), (10.2, 7.1, '读者证号', False), (11.4, 6.8, '姓名', False), (11.3, 5.7, '类型', False),
                     (11.3, 3.5, '院系', False), (8.6, 3.0, '状态', False), (8.6, 5.7, '登记时间', False)]:
    attr(x, y, t, k, *ER)
for (x, y, t, k) in [(5.2, 6.4, '记录 id', True), (7.0, 6.4, '借出时间', False), (4.6, 3.45, '应还时间', False), (7.6, 3.45, '归还时间', False), (6.1, 3.2, '状态', False)]:
    attr(x, y, t, k, *EL)
# 预约：读者与图书之间的关联实体（多对多），不改变库存
box(ax, *EV, 1.4, 0.6, '预约', fs=11, bold=True)
ax.plot([EB[0] + 0.7, EV[0] - 0.7], [4.3, 1.75], color=INK, lw=1.1); ax.text(3.3, 2.95, 'n', fontsize=10, color=INK)
ax.plot([ER[0] - 0.7, EV[0] + 0.7], [4.3, 1.75], color=INK, lw=1.1); ax.text(8.6, 2.6, 'm', fontsize=10, color=INK)
for (x, y, t, k) in [(5.0, 0.75, '记录 id', True), (6.1, 0.4, '预约时间', False), (7.2, 0.75, '有效期至', False), (3.7, 1.75, '状态', False)]:
    attr(x, y, t, k, *EV)
# 账号：1:0..1 关联读者；管理员为独立账号
box(ax, *EU, 1.4, 0.6, '账号', fs=11, bold=True)
diamond(ax, 10.2, 3.0, 1.5, 0.8, '拥有', fs=9.5)
ax.plot([10.2, 10.2], [4.3, 3.4], color=INK, lw=1.1); ax.text(10.35, 3.85, '1', fontsize=10, color=INK)
ax.plot([10.2, 10.2], [2.6, 1.85], color=INK, lw=1.1); ax.text(10.45, 2.2, '0..1', fontsize=9, color=INK)
for (x, y, t, k) in [(11.4, 0.85, '登录名', False), (10.2, 0.5, '密码哈希', False), (9.0, 0.85, '角色', False), (11.6, 1.9, '创建时间', False)]:
    attr(x, y, t, k, *EU)
save(fig, 'er.png')


# ---------------- 流程图 ----------------
def flow(name, steps, h, reject_label='ROLLBACK\n返回失败原因'):
    fig, ax = canvas(8.2, h)
    cx = 3.3; y = h - 0.55; prev = None
    rx = 7.0
    rejects = []
    kind_prev = None
    for kind, text in steps:
        hh = 0.95 if kind == 'dec' else 0.6
        if prev is not None:
            arrow(ax, cx, prev, cx, y + hh / 2, text='是' if kind_prev == 'dec' else None, tx=0.18, ty=0)
        if kind in ('start', 'end'):
            box(ax, cx, y, 3.0, hh, text, fs=9.5, round_=True)
        elif kind == 'dec':
            diamond(ax, cx, y, 3.5, hh, text, fs=8.8)
            arrow(ax, cx + 1.75, y, rx, y, text='否', ty=0.14)
            rejects.append(y)
        else:
            box(ax, cx, y, 3.6, hh, text, fs=9)
        prev = y - hh / 2; kind_prev = kind
        y -= hh + 0.45
    if rejects:
        top, bot = rejects[0], rejects[-1]
        ax.plot([rx, rx], [top, bot], color=INK, lw=1.1)
        box(ax, rx, bot - 0.95, 2.3, 0.85, reject_label, fs=8.8)
        arrow(ax, rx, bot, rx, bot - 0.95 + 0.425)
    save(fig, name)


flow('flow-borrow.png', [
    ('start', '开始：借阅请求(图书id, 读者id, 借期)'),
    ('dec', '管理员，或读者本人？'),
    ('dec', '参数合法？\n(id>0，1≤借期≤365)'),
    ('proc', 'BEGIN TRANSACTION'),
    ('dec', '读者存在且状态正常？'),
    ('dec', '图书存在且可借册数>0？'),
    ('dec', '该读者对此书无未归还记录？'),
    ('dec', '条件扣减库存成功？\n(WHERE available>0，影响 1 行)'),
    ('dec', '插入借阅记录成功？'),
    ('proc', '消掉该读者对此书的预约\n（无预约则无影响）'),
    ('proc', 'COMMIT'),
    ('end', '结束：返回借阅成功与记录号')], 15.1, '拒绝/ROLLBACK\n返回失败原因')
flow('flow-return.png', [
    ('start', '开始：归还请求(借阅记录id)'),
    ('dec', '当前为管理员会话？'),
    ('proc', 'BEGIN TRANSACTION'),
    ('dec', '记录存在且未归还？'),
    ('dec', '更新归还时间与状态成功？\n(WHERE return_at IS NULL，影响 1 行)'),
    ('dec', '恢复库存成功？\n(WHERE available<total，影响 1 行)'),
    ('proc', 'COMMIT'),
    ('end', '结束：返回归还成功')], 10.4, '拒绝/ROLLBACK\n返回失败原因')
flow('flow-login.png', [
    ('start', '开始：登录请求(账号, 密码)'),
    ('dec', '账号与密码均非空？'),
    ('proc', '按登录名查询 users 表'),
    ('dec', '账号存在？\n（不存在但读者证号存在时\n自动补建读者账号）'),
    ('dec', 'PBKDF2 重算哈希\n与保存值一致？'),
    ('proc', '建立会话：记录当前用户与角色'),
    ('end', '结束：按角色进入管理员/读者界面')], 8.5, '登录失败\n统一提示“账号或密码错误”')
flow('flow-reserve.png', [
    ('start', '开始：预约请求(图书id, 读者id)'),
    ('dec', '管理员，或读者本人？'),
    ('dec', '读者存在且未冻结？'),
    ('dec', '图书存在？'),
    ('dec', '该读者未借阅此书？'),
    ('dec', '该读者对此书无未处理预约？'),
    ('proc', '写入预约记录：状态 ACTIVE\n有效期 = 当前时间 + 3 天'),
    ('end', '结束：预约成功，等待管理员确认')], 9.9, '预约失败\n返回失败原因')

# ---------------- 性能对比图 ----------------
J = {d: json.load(open(f'{ROOT}/results/summary-{d}.json')) for d in ['1k', '10k', '100k']}
titles = ['题名精确查询', '题名包含式模糊查询', '读者借阅记录检索']
C_NO, C_IDX = '#eb6834', '#2a78d6'
fig, axes = plt.subplots(1, 3, figsize=(11, 3.9), dpi=200, sharey=True)
for k, ax in enumerate(axes):
    no = [J[d]['scenarios'][k]['no_index']['median_us_per_query'] for d in J]
    ix = [J[d]['scenarios'][k]['indexed']['median_us_per_query'] for d in J]
    xs = range(3); bw = 0.36
    b1 = ax.bar([x - bw / 2 - 0.01 for x in xs], no, bw, color=C_NO, label='无索引')
    b2 = ax.bar([x + bw / 2 + 0.01 for x in xs], ix, bw, color=C_IDX, label='有索引')
    ax.set_yscale('log'); ax.set_ylim(1, 20000)
    for bars, vals in ((b1, no), (b2, ix)):
        for b, v in zip(bars, vals):
            ax.text(b.get_x() + b.get_width() / 2, v * 1.12, f'{v:.1f}' if v < 100 else f'{v:.0f}', ha='center', va='bottom', fontsize=7.5, color='#52514e')
    ax.set_xticks(list(xs)); ax.set_xticklabels(['1千条', '1万条', '10万条'], fontsize=9, color='#52514e')
    ax.set_title(titles[k], fontsize=10.5, color='#0b0b0b')
    ax.grid(axis='y', color='#e1e0d9', lw=0.6); ax.set_axisbelow(True)
    for s in ['top', 'right', 'left']: ax.spines[s].set_visible(False)
    ax.spines['bottom'].set_color('#c3c2b7'); ax.tick_params(axis='y', colors='#898781', labelsize=8, length=0)
    ax.tick_params(axis='x', length=0); ax.tick_params(which='minor', length=0)
axes[0].set_ylabel('单次查询中位数耗时（微秒，对数坐标）', fontsize=9, color='#52514e')
h, l = axes[0].get_legend_handles_labels()
fig.legend(h, l, loc='upper center', ncol=2, frameon=False, fontsize=9.5, bbox_to_anchor=(0.5, 1.0))
fig.tight_layout(rect=(0, 0, 1, 0.92))
fig.savefig(OUT + 'bench.png', dpi=200, facecolor='white'); plt.close(fig)
print('diagrams done ->', OUT)
