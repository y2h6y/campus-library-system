#!/usr/bin/env python3
"""把 lib-benchmark 输出的 JSON 汇总成 Markdown 表格。

用法：
    python3 scripts/summarize.py --results results --out docs/实验结果.md
"""

import argparse
import glob
import json
import os
from typing import Any, Dict, List

SCENARIO_TITLES = {
    "title_exact": "题名精确查询",
    "title_contains": "题名包含式模糊查询",
    "reader_loans": "读者借阅记录检索",
}


def load_summaries(results_dir: str) -> List[Dict[str, Any]]:
    paths = sorted(glob.glob(os.path.join(results_dir, "summary-*.json")))
    order = {"1k": 0, "10k": 1, "100k": 2}
    data = []
    for path in paths:
        with open(path, "r", encoding="utf-8") as fh:
            data.append(json.load(fh))
    data.sort(key=lambda d: order.get(d.get("dataset", ""), 99))
    return data


def fmt(value: float, digits: int = 2) -> str:
    if value is None:
        return "—"
    if value == 0:
        return "0"
    if abs(value) < 0.01:
        return f"{value:.4f}"
    return f"{value:.{digits}f}"


def render(summaries: List[Dict[str, Any]]) -> str:
    lines: List[str] = []
    lines.append("# 实验结果：索引对查询性能的影响\n")
    lines.append("> 本文件由 `scripts/summarize.py` 自动生成，数据来源于 `results/summary-*.json`。")
    lines.append("> 表中耗时为「单次查询平均耗时」，含 prepare + execute + 取回结果行；")
    lines.append("> 每组预热 5 轮后重复测量，索引构建与 ANALYZE 时间不计入。\n")

    # 实验环境
    if summaries:
        env = summaries[0].get("environment", {})
        lines.append("## 实验环境\n")
        lines.append("| 项目 | 取值 |")
        lines.append("| --- | --- |")
        for key, label in [
            ("os", "操作系统"),
            ("kernel", "内核"),
            ("cpu", "处理器"),
            ("memory_gb", "内存（GB）"),
            ("cpu_arch", "架构"),
            ("qt_version", "Qt 版本"),
            ("compiler", "编译器"),
            ("build_date", "实验时间"),
        ]:
            if key in env and env[key] not in ("", None):
                lines.append(f"| {label} | {env[key]} |")
        lines.append("")

    # 数据规模
    lines.append("## 数据集规模\n")
    lines.append("| 数据集 | 图书 | 读者 | 借阅记录 | 重复次数 | 每组样本数 |")
    lines.append("| --- | --- | --- | --- | --- | --- |")
    for s in summaries:
        cards = s.get("cards", {})
        lines.append(
            f"| {s.get('dataset')} | {cards.get('books', 0)} | {cards.get('readers', 0)} "
            f"| {cards.get('loans', 0)} | {s.get('reps')} | {s.get('samples_per_group')} |"
        )
    lines.append("")

    # 主表：各场景 × 各数据集
    for scenario_key, scenario_title in SCENARIO_TITLES.items():
        rows = []
        for s in summaries:
            for sc in s.get("scenarios", []):
                if sc.get("scenario") != scenario_key:
                    continue
                with_idx = sc.get("indexed", {})
                no_idx = sc.get("no_index", {})
                rows.append(
                    (
                        s.get("dataset"),
                        no_idx.get("median_us_per_query", 0.0),
                        with_idx.get("median_us_per_query", 0.0),
                        no_idx.get("p95_us_per_query", 0.0),
                        with_idx.get("p95_us_per_query", 0.0),
                        sc.get("speedup_median", 0.0),
                        sc.get("results_identical", False),
                        no_idx.get("plan", ""),
                        with_idx.get("plan", ""),
                    )
                )
        if not rows:
            continue
        lines.append(f"## {scenario_title}\n")
        lines.append(
            "| 数据集 | 无索引 中位数(µs) | 有索引 中位数(µs) | 无索引 P95(µs) "
            "| 有索引 P95(µs) | 中位数加速比 | 结果集合一致 |"
        )
        lines.append("| --- | --- | --- | --- | --- | --- | --- |")
        for r in rows:
            lines.append(
                f"| {r[0]} | {fmt(r[1])} | {fmt(r[2])} | {fmt(r[3])} | {fmt(r[4])} "
                f"| {fmt(r[5])}× | {'是' if r[6] else '**否**'} |"
            )
        lines.append("")
        lines.append("<details><summary>查询计划</summary>\n")
        for r in rows:
            lines.append(f"- **{r[0]}** 无索引：`{r[7]}`　有索引：`{r[8]}`")
        lines.append("\n</details>\n")

    # 索引构建耗时
    lines.append("## 索引构建耗时\n")
    lines.append("| 数据集 | " + " | ".join(_index_names(summaries)) + " |")
    lines.append("| --- | " + " | ".join(["---"] * len(_index_names(summaries))) + " |")
    for s in summaries:
        build = s.get("index_build_ms", {})
        cells = [fmt(build.get(name, 0.0), 1) + " ms" for name in _index_names(summaries)]
        lines.append(f"| {s.get('dataset')} | " + " | ".join(cells) + " |")
    lines.append("")

    # 写入成本
    lines.append("## 写入成本（批量插入 2 万行）\n")
    lines.append("| 数据集 | 无索引(ms) | 有索引(ms) | 倍数 |")
    lines.append("| --- | --- | --- | --- |")
    for s in summaries:
        w = s.get("write_cost", {})
        if not w:
            continue
        lines.append(
            f"| {s.get('dataset')} | {fmt(w.get('plain_ms', 0.0), 1)} "
            f"| {fmt(w.get('with_index_ms', 0.0), 1)} | {fmt(w.get('overhead_ratio', 0.0))}× |"
        )
    lines.append("")
    return "\n".join(lines)


def _index_names(summaries: List[Dict[str, Any]]) -> List[str]:
    names: List[str] = []
    for s in summaries:
        for name in s.get("index_build_ms", {}).keys():
            if name not in names:
                names.append(name)
    return names


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--results", default="results")
    parser.add_argument("--out", default="docs/实验结果.md")
    args = parser.parse_args()

    summaries = load_summaries(args.results)
    if not summaries:
        raise SystemExit(f"未在 {args.results} 找到 summary-*.json，请先运行 run_experiments.sh")

    content = render(summaries)
    os.makedirs(os.path.dirname(args.out) or ".", exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as fh:
        fh.write(content)
    print(f"已写入 {args.out}（{len(summaries)} 个数据集）")


if __name__ == "__main__":
    main()
