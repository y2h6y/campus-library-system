#!/usr/bin/env bash
#
# 一键运行全部实验：构建 → 生成 1k/10k/100k 数据集 → 基准测试 → 一致性验证 → 汇总
#
# 用法：
#   scripts/run_experiments.sh                     # 全部数据集，默认 30 次重复
#   REPS=50 scripts/run_experiments.sh             # 自定义重复次数
#   SIZES="1000 10000" scripts/run_experiments.sh  # 只跑部分数据集
#
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD:-$ROOT/build}"
DATA="$ROOT/data"
RESULTS="$ROOT/results"
LOGS="$RESULTS/logs"
REPS="${REPS:-30}"
WARMUP="${WARMUP:-5}"
SAMPLES="${SAMPLES:-50}"
SIZES="${SIZES:-1000 10000 100000}"

mkdir -p "$DATA" "$RESULTS" "$LOGS" "$ROOT/docs"

# ---------------------------------------------------------------------------
# 构建
# ---------------------------------------------------------------------------
PREFIX_ARGS=()
if command -v brew >/dev/null 2>&1 && brew --prefix qt >/dev/null 2>&1; then
    PREFIX_ARGS+=(-DCMAKE_PREFIX_PATH="$(brew --prefix qt)")
fi

echo "==> 配置与构建（Release）"
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release "${PREFIX_ARGS[@]}" >"$LOGS/build.log" 2>&1
cmake --build "$BUILD" -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" >>"$LOGS/build.log" 2>&1
echo "    构建完成：$BUILD"

# ---------------------------------------------------------------------------
# 一致性验证（与数据规模无关，先跑，失败即中止）
# ---------------------------------------------------------------------------
echo "==> 一致性验证"
"$BUILD/lib-consistency" | tee "$LOGS/consistency.log"

# ---------------------------------------------------------------------------
# 单元测试
# ---------------------------------------------------------------------------
echo "==> 单元测试"
(cd "$BUILD" && ctest --output-on-failure) | tee "$LOGS/ctest.log"

# ---------------------------------------------------------------------------
# 各规模数据集
# ---------------------------------------------------------------------------
for SIZE in $SIZES; do
    if [ "$SIZE" -ge 100000 ]; then
        LABEL="100k"
    elif [ "$SIZE" -ge 10000 ]; then
        LABEL="10k"
    else
        LABEL="1k"
    fi
    DB="$DATA/library-$LABEL.db"

    echo "==> 生成数据集 ${LABEL}（${SIZE} 本图书）"
    "$BUILD/lib-datagen" \
        --db "$DB" \
        --books "$SIZE" \
        --readers "$((SIZE / 4))" \
        --loans "$((SIZE / 2))" \
        --seed 20261116 \
        --force | tee "$LOGS/datagen-$LABEL.log"

    echo "==> 基准测试 $LABEL"
    "$BUILD/lib-benchmark" \
        --db "$DB" \
        --dataset "$LABEL" \
        --reps "$REPS" \
        --warmup "$WARMUP" \
        --samples "$SAMPLES" \
        --seed 20261116 \
        --out "$RESULTS" | tee "$LOGS/benchmark-$LABEL.log"
done

# ---------------------------------------------------------------------------
# 汇总为 Markdown 表格
# ---------------------------------------------------------------------------
echo "==> 汇总结果"
python3 "$ROOT/scripts/summarize.py" \
    --results "$RESULTS" \
    --out "$ROOT/docs/实验结果.md" \
    && echo "    已写入 docs/实验结果.md"

echo
echo "全部实验完成。原始数据：$RESULTS"
