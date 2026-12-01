# 校园图书借阅管理系统

面向校园小型图书室单机场景的图书借阅管理系统（C++17 / Qt 6 Widgets / SQLite），
同时附带一套可复现的**性能与一致性实验**：索引对查询耗时的影响、事务回滚效果验证。

配套研究报告见 [`docs/研究报告.md`](docs/研究报告.md)，实验汇总见 [`docs/实验结果.md`](docs/实验结果.md)。

![界面截图](docs/ui-screenshot.png)

---

## 功能

| 模块 | 能力 |
| --- | --- |
| 图书管理 | 新增 / 修改 / 删除；按题名、作者、ISBN 检索；仅显示可借；ISBN 唯一约束；有未归还记录时禁止删除 |
| 读者管理 | 登记 / 修改 / 删除；按证号、姓名、院系检索；状态分正常 / 冻结，冻结读者禁止借阅 |
| 借阅归还 | 按读者证号 + 图书 ISBN 借阅，自选借期 1–365 天；在借清单实时展示；选中记录一键归还 |
| 条件查询 | 图书多条件组合查询；按读者证号检索其全部借阅历史（含已归还） |
| 统计 | 馆藏总册数、可借册数、在借数、逾期数、读者数；分类分布；借阅热门图书；逾期清单 |

业务规则全部在业务层强制：**库存不足拒绝、重复借阅拒绝、重复归还拒绝、有未归还记录不允许删除**，
事务中途失败时库存与借阅记录同时回滚。

---

## 目录结构

```
campus-library/
├── CMakeLists.txt
├── include/library/          # 业务层与数据访问层头文件
│   ├── Entities.h            # Book / Reader / Loan / OperationResult
│   ├── Database.h            # 连接、建表、索引开关
│   ├── BookRepository.h
│   ├── ReaderRepository.h
│   ├── LoanRepository.h
│   ├── StatsRepository.h
│   └── LibraryService.h      # 业务逻辑层（借还事务编排）
├── src/
│   ├── main.cpp              # 程序入口（含 --demo 演示数据）
│   ├── data/                 # 数据访问层实现
│   └── service/              # 业务层实现
├── ui/                       # 界面层（Qt Widgets）
│   ├── MainWindow.*          # 主窗口 + 标签页
│   ├── Page.h                # 页面基类
│   └── BookPage / ReaderPage / LoanPage / QueryPage / StatsPage
├── tools/                    # 命令行工具
│   ├── datagen_main.cpp      # lib-datagen   测试数据生成
│   ├── benchmark_main.cpp    # lib-benchmark 查询基准测试
│   └── consistency_main.cpp  # lib-consistency 一致性 / 回滚验证
├── tests/
│   ├── test_core.cpp         # 核心业务单元测试（QtTest）
│   └── test_ui.cpp           # 界面离屏冒烟测试（会生成截图）
├── scripts/
│   ├── run_experiments.sh    # 一键跑完全部实验
│   └── summarize.py          # 结果汇总为 Markdown
├── docs/
│   ├── 研究报告.md
│   └── 实验结果.md            # 脚本自动生成
├── data/                     # 生成的数据集（不入库）
└── results/                  # 原始数据与日志（不入库）
```

---

## 环境要求

| 依赖 | 版本 | 说明 |
| --- | --- | --- |
| C++ 编译器 | 支持 C++17 | 本项目在 Apple clang 21 / GCC 11+ 下验证 |
| CMake | ≥ 3.21 | |
| Qt | 6.2 或更高（验证版本 6.12.1） | 需要 **Core / Sql / Widgets / Test** 模块，以及 **QSQLITE** 驱动 |
| Python 3 | 3.8+ | 仅用于结果汇总脚本 |

### 安装 Qt（macOS）

```bash
brew install qt
```

安装后 `qmake6 -query QT_VERSION` 应能输出 6.x 版本号。

### 安装 Qt（Ubuntu / Debian）

```bash
sudo apt install build-essential cmake qt6-base-dev libqt6sql6-sqlite
```

---

## 构建

```bash
cd campus-library

# macOS：把 brew 的 Qt 路径交给 CMake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"

# Linux：Qt 在系统路径下时不需要 CMAKE_PREFIX_PATH
# cmake -S . -B build -DCMAKE_BUILD_TYPE=Release

cmake --build build -j
```

产物：

| 可执行文件 | 用途 |
| --- | --- |
| `build/campus-library` | 图形界面主程序 |
| `build/lib-datagen` | 生成可复现测试数据 |
| `build/lib-benchmark` | 查询性能基准测试 |
| `build/lib-consistency` | 一致性与事务回滚验证 |
| `build/lib-tests` | 单元测试 |
| `build/lib-ui-tests` | 界面离屏冒烟测试 |

---

## 启动界面

```bash
# 使用默认数据库 ./data/library.db（目录不存在会自动创建）
./build/campus-library

# 指定数据库文件
./build/campus-library --db data/library.db

# 数据库为空时写入 5 本图书 + 3 位读者的演示数据，便于直接体验
./build/campus-library --demo
```

界面分五个标签页：**图书管理 / 读者管理 / 借阅归还 / 条件查询 / 统计**。
底部状态栏显示当前数据库路径。

> 首次运行若数据库为空，建议加 `--demo`，否则各页面为空表。

### 典型操作路径

1. 「图书管理」新增一本书，或直接用 `--demo` 的演示数据；
2. 「读者管理」登记一位读者；
3. 「借阅归还」输入读者证号 + 图书 ISBN，点「借阅」；
4. 同一读者再借同一本书 → 会被拒绝并提示重复提交；
5. 在在借清单中选中记录点「归还所选记录」→ 库存恢复；再点一次会被拒绝；
6. 「统计」页查看馆藏概况、分类分布与逾期清单。

---

## 命令行工具

### 生成测试数据

```bash
./build/lib-datagen --db data/library-100k.db --books 100000 --readers 25000 --loans 50000 --seed 20261116 --force
```

- 固定种子，结果可复现；
- 数据全部为合成数据，**不含任何真实个人信息**；
- `--force` 会删除已存在的同名数据库文件。

### 查询基准测试

```bash
./build/lib-benchmark --db data/library-100k.db --dataset 100k \
                      --reps 30 --warmup 5 --samples 50 --out results
```

对比「有普通索引 / 无索引」下三个场景的单次查询耗时：

1. 题名精确查询 `WHERE title = ?`
2. 题名包含式模糊查询 `WHERE title LIKE '%kw%'`（预期无法利用普通索引）
3. 读者借阅记录检索 `WHERE reader_id = ?`

输出：
- `results/raw-<数据集>.csv`：逐轮原始耗时；
- `results/summary-<数据集>.json`：中位数 / 平均值 / P95 / 查询计划 / 结果集哈希 / 索引构建耗时 / 写入成本。

每组先预热 5 轮再测 30 轮，索引构建与 `ANALYZE` 时间不计入单次查询耗时。

### 一致性验证

```bash
./build/lib-consistency            # 正常输出
./build/lib-consistency --verbose  # 附带每一步的业务提示
```

覆盖：正常借还、库存不足、重复提交、冻结读者、事务中途失败（库存更新后 / 提交前）、
重复归还、归还中途失败、删除保护、全局不变量巡检，共 46 项检查。
**退出码 0 表示全部通过。**

---

## 一键跑完实验

```bash
./scripts/run_experiments.sh
```

依次执行：构建 → 一致性验证 → 单元测试 → 生成 1k/10k/100k 数据集 → 三档基准测试 → 汇总。

可用环境变量调整：

```bash
REPS=50 SIZES="1000 10000" ./scripts/run_experiments.sh
```

结果：

| 路径 | 内容 |
| --- | --- |
| `docs/实验结果.md` | 自动生成的汇总表（环境、规模、三场景对比、索引构建、写入成本） |
| `results/raw-*.csv` | 逐轮原始耗时 |
| `results/summary-*.json` | 汇总 JSON |
| `results/logs/` | 构建、数据生成、基准测试、测试日志 |

---

## 测试

```bash
cd build && ctest --output-on-failure
```

| 测试 | 内容 |
| --- | --- |
| `core-tests` | 图书/读者校验、借阅扣减、库存不足、重复借阅、冻结读者、重复归还、故障注入回滚、删除保护、条件查询、借阅历史 |
| `ui-tests` | 离屏构建主窗口，校验五个标签页存在，并渲染保存 `build/ui-screenshot.png` |

单独运行界面测试（无显示器环境）：

```bash
QT_QPA_PLATFORM=offscreen ./build/lib-ui-tests
```

---

## 架构

三层结构，界面层不直接执行 SQL、不直接改写库存：

```
界面层 (Qt Widgets)
    │  只调用 LibraryService
业务逻辑层 (LibraryService)  ← 借阅资格、库存、归还规则、事务编排
    │
数据访问层 (Repository)      ← 全部参数化 SQL、事务原语
    │
SQLite（单文件，WAL 模式，外键开启）
```

借阅流程：`校验读者与库存 → BEGIN → 条件扣减库存 → 新增借阅记录 → COMMIT / ROLLBACK`；
归还流程：`核验未归还记录 → 更新归还状态 → 恢复库存（上限保护）→ COMMIT / ROLLBACK`。

详细设计与实验结论见 [`docs/研究报告.md`](docs/研究报告.md)。

---

## 数据与隐私说明

- 所有测试数据由 `lib-datagen` 用固定种子生成，姓名为字表组合、读者证号为序号；
- 不收集、不存储手机号、身份证号等个人信息；
- 程序日志只记录操作结果，不记录读者敏感信息。

---

## 已知限制

- 界面表格单次最多展示 500 条，尚未实现分页；
- 统计与全量查询在主线程执行，数据量很大时会短暂卡顿（异步化为后续改进方向）；
- 题名包含式模糊查询无法利用普通索引，若需高效检索应改用前缀式 `LIKE 'x%'` 或 FTS5；
- 单机单用户场景，未实现账号体系与多实例并发写入的冲突重试。

---

## 许可与引用

- Qt 6：LGPLv3 / GPLv3 双许可（课程研究用途）；
- SQLite：公有领域（Public Domain）。
