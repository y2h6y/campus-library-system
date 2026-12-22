# 校园图书借阅管理系统

面向校园小型图书室单机场景的图书借阅管理系统（C++17 / Qt 6 Widgets / SQLite），支持**管理员 / 读者两种角色登录**，
同时附带一套可复现的**性能与一致性实验**：索引对查询耗时的影响、事务回滚效果验证。

配套研究报告见 [`docs/研究报告.md`](docs/研究报告.md)，实验汇总见 [`docs/实验结果.md`](docs/实验结果.md)。

![界面截图](docs/ui-screenshot.png)

---

## 功能

| 模块 | 能力 |
| --- | --- |
| 图书管理 | 新增 / 修改 / 删除；按题名、作者、ISBN 检索；仅显示可借；ISBN 唯一约束；有未归还记录时禁止删除 |
| 读者管理 | 登记 / 修改 / 删除；按证号、姓名、院系检索；状态分正常 / 冻结，冻结读者禁止借阅 |
| 借阅归还 | 按读者证号 + 图书 ISBN 借阅，自选借期 1–365 天；在借清单实时展示；选中记录一键归还（仅管理员） |
| 预约 | 读者对任意图书提交预约（有效期 3 天，过期自动失效），可查看并取消；管理员在「预约管理」页确认借出或取消。**预约不锁库存**，确认时才扣减，库存不足则确认失败、预约继续等待 |
| 自助借阅 | 读者在「图书查询」页选中图书后直接借阅（借期 30 天），自己借到时其预约自动变为“已借出” |
| 条件查询 | 图书多条件组合查询；按读者证号检索其全部借阅历史（含已归还） |
| 统计 | 馆藏总册数、可借册数、在借数、逾期数、读者数；分类分布；借阅热门图书；逾期清单 |

### 账号与角色

启动后先登录，按角色进入不同界面：

| 角色 | 登录账号 | 初始密码 | 可用功能 |
| --- | --- | --- | --- |
| 管理员 | `admin`（首次运行自动创建） | `admin123` | 全部功能：图书管理、读者管理、借阅归还、预约管理、条件查询、统计，以及重置读者密码 |
| 读者（学生/教师） | **读者证号**（登记读者时自动创建账号） | **`123456`** | 检索图书；为自己**自助借阅**（30 天）或**预约**；查看并取消自己的预约；查看**自己**的借阅记录（含逾期提醒）；修改自己的密码 |

- 登记读者时自动创建登录账号，登录名即读者证号，初始密码统一为 `123456`；修改读者证号时登录名同步变更，删除读者时账号一并删除。
- 登录后可在菜单「账号 → 修改密码」自行修改密码（至少 6 位，需校验原密码）；读者忘记密码时，管理员在「读者管理」页选中读者点「重置密码」即可恢复为 `123456`。
- 密码不以明文保存，使用 PBKDF2-HMAC-SHA256（随机盐、10000 次迭代）哈希后存入 `users` 表。
- 权限在业务层强制校验，而不只是隐藏界面按钮：读者不能新增/修改/删除图书与读者、不能归还、不能确认预约，替他人借阅或预约也会被拒绝（提示“权限不足”），也无法读取他人的借阅记录、预约与读者信息。
- 读者借阅和预约走与管理员完全相同的借阅事务（库存、重复借阅、冻结状态都再校验一次），区别只在入口的权限条件。
- 账号体系上线之前创建的数据库可直接升级使用：启动时自动建 `users` 表；旧读者在**首次登录**时自动补建账号。
- 内置管理员的默认密码仅用于首次体验，**实际使用前请先修改**。

业务规则全部在业务层强制：**库存不足拒绝、重复借阅拒绝、重复归还拒绝、有未归还记录不允许删除**，
事务中途失败时库存与借阅记录同时回滚。

---

## 目录结构

```
campus-library/
├── CMakeLists.txt
├── include/library/          # 业务层与数据访问层头文件
│   ├── Entities.h            # Book / Reader / Loan / Reservation / User / OperationResult
│   ├── Database.h            # 连接、建表、索引开关
│   ├── BookRepository.h
│   ├── ReaderRepository.h
│   ├── LoanRepository.h
│   ├── StatsRepository.h
│   ├── UserRepository.h      # 账号与密码哈希
│   ├── ReservationRepository.h # 预约记录
│   └── LibraryService.h      # 业务逻辑层（登录、权限、借还事务编排）
├── src/
│   ├── main.cpp              # 程序入口（登录 → 主窗口；含 --demo 演示数据）
│   ├── data/                 # 数据访问层实现
│   └── service/              # 业务层实现
├── ui/                       # 界面层（Qt Widgets）
│   ├── MainWindow.*          # 主窗口（按角色显示不同标签页）
│   ├── LoginDialog.*         # 登录框 / 修改密码对话框
│   ├── MyLoansPage.*         # 读者的“我的借阅”页
│   ├── MyReservationsPage.*   # 读者的“我的预约”页
│   ├── ReservationsPage.*     # 管理员的“预约管理”页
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
│   └── report-build/          # 实践课程报告的生成脚本（content.py / build.py / diagrams.py / screenshots.cpp）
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

程序启动后先弹出登录框：

- 以**管理员**登录，界面分六个标签页：**图书管理 / 读者管理 / 借阅归还 / 条件查询 / 统计 / 预约管理**；
- 以**读者**登录，只有三个标签页：**图书查询（可借阅、预约）/ 我的借阅 / 我的预约**。

菜单「账号」可修改密码或退出登录（退出后回到登录框，可切换身份）；窗口右下角状态栏也有一个「退出登录」按钮——macOS 上 Qt 把菜单栏放在屏幕顶部，窗口里看不到“账号”菜单，用按钮更直观。Windows / Linux 上菜单栏就在窗口内，两种入口都可用。
底部状态栏显示当前数据库路径。

> 首次运行若数据库为空，建议加 `--demo`，否则各页面为空表。演示数据包含 3 位读者：`S2023001`、`S2023002`、`T2020001`，密码均为 `123456`；管理员账号 `admin` / `admin123`。

### 典型操作路径

0. 以 `admin` / `admin123` 登录；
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
| `core-tests` | 图书/读者校验、借阅扣减、库存不足、重复借阅、冻结读者、重复归还、故障注入回滚、删除保护、条件查询、借阅历史；**登录与权限**：管理员/读者登录、默认密码、错误凭据、密码哈希存储、读者越权写操作被拒绝、读者只能看到自己的数据、修改与重置密码、账号随读者增改删同步、旧读者首次登录补建账号；**预约与自助借阅**：读者自助借阅与替他人借阅被拒、预约完整流程、预约规则（冻结/已借未还/重复预约/删除保护/确认借完的书）、取消与过期（共 29 项） |
| `ui-tests` | 离屏构建管理员主窗口，校验六个标签页存在；构建读者主窗口，校验只有“图书查询 / 我的借阅 / 我的预约”三个标签页、有“借阅/预约”按钮且无增删改按钮；点击“退出登录”验证回到登录框；并渲染保存 `build/ui-screenshot.png` |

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
- 登录密码只保存加盐哈希，不保存明文；
- 程序日志只记录操作结果，不记录读者敏感信息。

---

## 已知限制

- 界面表格单次最多展示 500 条，尚未实现分页；
- 统计与全量查询在主线程执行，数据量很大时会短暂卡顿（异步化为后续改进方向）；
- 题名包含式模糊查询无法利用普通索引，若需高效检索应改用前缀式 `LIKE 'x%'` 或 FTS5；
- 账号体系为单机本地账号：未实现登录失败锁定、密码找回（需管理员重置）和操作审计日志；内置管理员默认密码需用户自行修改；
- 预约不锁库存、不做多人排队和到期通知，过期后需读者重新预约；
- 读者不能自助归还，归还仍需到柜台由管理员办理；
- 单机场景，未实现多实例并发写入的冲突重试。

---

## 许可与引用

- Qt 6：LGPLv3 / GPLv3 双许可（课程研究用途）；
- SQLite：公有领域（Public Domain）。
