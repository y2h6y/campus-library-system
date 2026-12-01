/**
 * 查询性能基准测试
 *
 * 在同一数据库、同一编译配置下，对比“有普通字段索引”和“无索引”两种情况下的：
 *   1. 题名精确查询        SELECT id FROM books WHERE title = ?
 *   2. 题名包含式模糊查询  SELECT id FROM books WHERE title LIKE '%kw%'
 *   3. 读者借阅记录检索    SELECT id FROM loans WHERE reader_id = ?
 *
 * 每次测量包含 prepare + exec + 取回全部结果行，与程序中实际调用方式一致。
 * 预热轮次不计入统计；索引构建与 ANALYZE 时间不计入单次查询耗时，单独记录。
 *
 * 用法：
 *   lib-benchmark --db data/library-100k.db --dataset 100k --reps 30 --out results
 */
#include "library/Database.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSqlError>
#include <QSqlQuery>
#include <QSysInfo>
#include <QTextStream>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// 统计工具
// ---------------------------------------------------------------------------
struct Stat {
    double meanUs   = 0;
    double medianUs = 0;
    double p95Us    = 0;
    double minUs    = 0;
    double maxUs    = 0;
};

Stat summarize(const std::vector<double> &values)
{
    Stat s;
    if (values.empty())
        return s;
    std::vector<double> sorted = values;
    std::sort(sorted.begin(), sorted.end());

    double sum = 0;
    for (double v : sorted)
        sum += v;
    s.meanUs = sum / static_cast<double>(sorted.size());
    s.minUs  = sorted.front();
    s.maxUs  = sorted.back();

    const size_t n = sorted.size();
    s.medianUs = (n % 2 == 1) ? sorted[n / 2]
                              : (sorted[n / 2 - 1] + sorted[n / 2]) / 2.0;
    const size_t idx = static_cast<size_t>(std::ceil(0.95 * static_cast<double>(n)));
    s.p95Us = sorted[std::min(n - 1, idx == 0 ? 0 : idx - 1)];
    return s;
}

/// FNV-1a：用于校验两种索引模式下结果集合是否一致（排序后计算，与行序无关）
quint64 hashIds(QVector<qint64> ids)
{
    std::sort(ids.begin(), ids.end());
    quint64 h = 1469598103934665603ULL;
    for (qint64 id : ids) {
        const quint64 v = static_cast<quint64>(id);
        for (int i = 0; i < 8; ++i) {
            h ^= (v >> (i * 8)) & 0xFFULL;
            h *= 1099511628211ULL;
        }
        h ^= 0x2CULL;
        h *= 1099511628211ULL;
    }
    return h;
}

// ---------------------------------------------------------------------------
// 环境信息
// ---------------------------------------------------------------------------
QString runCommand(const QString &program, const QStringList &args)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(3000))
        return QString();
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

QJsonObject collectEnvironment()
{
    QJsonObject o;
    o.insert(QStringLiteral("os"), QSysInfo::prettyProductName());
    o.insert(QStringLiteral("kernel"),
             QSysInfo::kernelType() + QLatin1Char(' ') + QSysInfo::kernelVersion());
    o.insert(QStringLiteral("cpu_arch"), QSysInfo::currentCpuArchitecture());
    o.insert(QStringLiteral("qt_version"), QString::fromLatin1(qVersion()));
    o.insert(QStringLiteral("compiler"), QStringLiteral(__VERSION__));
    o.insert(QStringLiteral("build_date"),
             QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));

#ifdef Q_OS_MACOS
    const QString cpu = runCommand(QStringLiteral("sysctl"), {QStringLiteral("-n"), QStringLiteral("machdep.cpu.brand_string")});
    const QString mem = runCommand(QStringLiteral("sysctl"), {QStringLiteral("-n"), QStringLiteral("hw.memsize")});
#else
    const QString cpu = runCommand(QStringLiteral("sh"), {QStringLiteral("-c"),
        QStringLiteral("grep -m1 'model name' /proc/cpuinfo | cut -d: -f2")});
    const QString mem = runCommand(QStringLiteral("sh"), {QStringLiteral("-c"),
        QStringLiteral("grep MemTotal /proc/meminfo | awk '{print $2*1024}'")});
#endif
    o.insert(QStringLiteral("cpu"), cpu);
    const double memBytes = mem.toDouble();
    if (memBytes > 0)
        o.insert(QStringLiteral("memory_gb"), std::round(memBytes / 1073741824.0 * 10) / 10.0);
    return o;
}

// ---------------------------------------------------------------------------
// 查询计划
// ---------------------------------------------------------------------------
QString explainPlan(QSqlDatabase &db, const QString &sql, const QVariantList &binds)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("EXPLAIN QUERY PLAN ") + sql);
    for (const QVariant &v : binds)
        q.addBindValue(v);
    if (!q.exec())
        return QStringLiteral("(EXPLAIN 失败: %1)").arg(q.lastError().text());

    QStringList parts;
    while (q.next())
        parts << q.value(3).toString();
    return parts.join(QStringLiteral(" | "));
}

// ---------------------------------------------------------------------------
// 索引模式切换
// ---------------------------------------------------------------------------
bool setMode(QSqlDatabase &db, bool withIndexes, QString *error)
{
    if (withIndexes) {
        for (const auto &pair : lib::Database::auxiliaryIndexes()) {
            if (!lib::Database::setIndexEnabled(db, pair.first, true, error))
                return false;
        }
    } else {
        if (!lib::Database::dropAllAuxiliaryIndexes(db, error))
            return false;
    }
    // 让 SQLite 按当前索引状态重新收集统计信息；此耗时不计入查询耗时
    QSqlQuery q(db);
    q.exec(QStringLiteral("ANALYZE"));
    return true;
}

// ---------------------------------------------------------------------------
// 采样
// ---------------------------------------------------------------------------
struct Sample {
    QString key;
    bool    hit = true;
};

std::vector<Sample> sampleTitles(QSqlDatabase &db, std::mt19937_64 &rng,
                                 int count, qint64 maxId)
{
    std::vector<Sample> samples;
    if (maxId <= 0)
        return samples;
    std::uniform_int_distribution<qint64> dist(1, maxId);
    const int misses = count / 2;
    const int hits   = count - misses;

    for (int i = 0; i < hits; ++i) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT title FROM books WHERE id = ?"));
        q.addBindValue(dist(rng));
        if (q.exec() && q.next())
            samples.push_back({q.value(0).toString(), true});
    }
    // 未命中样本：真实题名 + 不存在于库中的后缀
    for (int i = 0; i < misses && !samples.empty(); ++i) {
        const QString base = samples[static_cast<size_t>(i % samples.size())].key;
        samples.push_back({base + QStringLiteral("·第7版"), false});
    }
    return samples;
}

std::vector<Sample> sampleReaders(std::mt19937_64 &rng, int count, qint64 maxId)
{
    std::vector<Sample> samples;
    if (maxId <= 0)
        return samples;
    std::uniform_int_distribution<qint64> dist(1, maxId);
    const int misses = count / 2;
    for (int i = 0; i < count - misses; ++i)
        samples.push_back({QString::number(dist(rng)), true});
    for (int i = 0; i < misses; ++i)
        samples.push_back({QString::number(maxId + 1000000 + i), false});
    return samples;
}

const char *kContainsKeywords[] = {"计算机", "数学", "文学", "哲学", "管理", "导论"};

// ---------------------------------------------------------------------------
// 单场景测量
// ---------------------------------------------------------------------------
struct ScenarioOutcome {
    Stat             stat;
    QVector<double>  rawUs;
    qint64           lastRowCount = 0;
    quint64          lastHash     = 0;
    QString          plan;
};

ScenarioOutcome measure(QSqlDatabase &db, const QString &sql,
                        const std::vector<Sample> &samples,
                        int warmup, int reps)
{
    auto executeAll = [&](quint64 *hashOut, qint64 *rowsOut) {
        QVector<qint64> ids;
        qint64 rows = 0;
        for (const Sample &s : samples) {
            QSqlQuery q(db);
            q.prepare(sql);
            q.addBindValue(s.key);
            if (q.exec()) {
                while (q.next()) {
                    ids.append(q.value(0).toLongLong());
                    ++rows;
                }
            }
        }
        if (hashOut)
            *hashOut = hashIds(ids);
        if (rowsOut)
            *rowsOut = rows;
    };

    for (int i = 0; i < warmup; ++i) {
        quint64 h = 0;
        qint64 r = 0;
        executeAll(&h, &r);
    }

    ScenarioOutcome outcome;
    outcome.rawUs.reserve(reps);
    for (int rep = 0; rep < reps; ++rep) {
        const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
        // 使用高精度计时器，避免毫秒级分辨率
        QElapsedTimer timer;
        timer.start();
        quint64 h = 0;
        qint64 r = 0;
        executeAll(&h, &r);
        const double us = static_cast<double>(timer.nsecsElapsed()) / 1000.0;
        (void)t0;
        outcome.rawUs.append(us);
        outcome.lastHash     = h;
        outcome.lastRowCount = r;
    }
    outcome.stat = summarize(std::vector<double>(outcome.rawUs.begin(), outcome.rawUs.end()));
    return outcome;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("lib-benchmark"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("索引对查询性能影响的基准测试"));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("db"), QStringLiteral("目标数据库文件"), QStringLiteral("path")});
    parser.addOption({QStringLiteral("dataset"), QStringLiteral("数据集标签，如 1k/10k/100k"), QStringLiteral("label"), QStringLiteral("unknown")});
    parser.addOption({QStringLiteral("reps"), QStringLiteral("每组重复次数（默认 30）"), QStringLiteral("n"), QStringLiteral("30")});
    parser.addOption({QStringLiteral("warmup"), QStringLiteral("预热轮数（默认 5）"), QStringLiteral("n"), QStringLiteral("5")});
    parser.addOption({QStringLiteral("samples"), QStringLiteral("每个样本集包含的查询条数（默认 50）"), QStringLiteral("n"), QStringLiteral("50")});
    parser.addOption({QStringLiteral("seed"), QStringLiteral("采样随机种子（默认 20261116）"), QStringLiteral("n"), QStringLiteral("20261116")});
    parser.addOption({QStringLiteral("out"), QStringLiteral("结果输出目录（默认 results）"), QStringLiteral("dir"), QStringLiteral("results")});
    parser.process(app);

    const QString dbPath = parser.value(QStringLiteral("db"));
    const QString dataset = parser.value(QStringLiteral("dataset"));
    const int reps     = parser.value(QStringLiteral("reps")).toInt();
    const int warmup   = parser.value(QStringLiteral("warmup")).toInt();
    const int samplesN = parser.value(QStringLiteral("samples")).toInt();
    const quint64 seed = parser.value(QStringLiteral("seed")).toULongLong();
    const QString outDir = parser.value(QStringLiteral("out"));

    if (dbPath.isEmpty()) {
        QTextStream(stderr) << "错误：必须用 --db 指定数据库文件\n";
        return 2;
    }
    QDir().mkpath(outDir);

    lib::Database db(QStringLiteral("benchmark"));
    QString error;
    if (!db.open(dbPath, &error)) {
        QTextStream(stderr) << "打开数据库失败：" << error << "\n";
        return 1;
    }
    QSqlDatabase &conn = db.db();

    // 数据集规模
    qint64 bookRows = 0, readerRows = 0, loanRows = 0, maxBookId = 0, maxReaderId = 0;
    {
        QSqlQuery q(conn);
        if (q.exec(QStringLiteral("SELECT COUNT(*), COALESCE(MAX(id),0) FROM books")) && q.next()) {
            bookRows  = q.value(0).toLongLong();
            maxBookId = q.value(1).toLongLong();
        }
        if (q.exec(QStringLiteral("SELECT COUNT(*), COALESCE(MAX(id),0) FROM readers")) && q.next()) {
            readerRows  = q.value(0).toLongLong();
            maxReaderId = q.value(1).toLongLong();
        }
        if (q.exec(QStringLiteral("SELECT COUNT(*) FROM loans")) && q.next())
            loanRows = q.value(0).toLongLong();
    }

    std::mt19937_64 rng(seed);
    const std::vector<Sample> titleSamples = sampleTitles(conn, rng, samplesN, maxBookId);
    const std::vector<Sample> readerSamples = sampleReaders(rng, samplesN, maxReaderId);

    // 三个场景
    struct Scenario {
        QString name;
        QString sql;
        QString indexName;
        const std::vector<Sample> *samples;
    };

    std::vector<Sample> containsSamples;
    for (const char *kw : kContainsKeywords)
        containsSamples.push_back({QString::fromUtf8(kw), true});

    const std::vector<Scenario> scenarios = {
        {QStringLiteral("title_exact"),
         QStringLiteral("SELECT id FROM books WHERE title = ?"),
         QStringLiteral("idx_books_title"), &titleSamples},
        {QStringLiteral("title_contains"),
         QStringLiteral("SELECT id FROM books WHERE title LIKE ?"),
         QString(), &containsSamples},
        {QStringLiteral("reader_loans"),
         QStringLiteral("SELECT id FROM loans WHERE reader_id = ?"),
         QStringLiteral("idx_loans_reader"), &readerSamples},
    };

    QTextStream out(stdout);
    out << QStringLiteral("数据集=%1  图书=%2  读者=%3  借阅=%4\n")
               .arg(dataset).arg(bookRows).arg(readerRows).arg(loanRows);
    out << QStringLiteral("重复=%1  预热=%2  样本/组=%3  种子=%4\n\n")
               .arg(reps).arg(warmup).arg(samplesN).arg(seed);

    QJsonArray scenarioResults;
    QFile rawCsv(QDir(outDir).filePath(QStringLiteral("raw-%1.csv").arg(dataset)));
    if (!rawCsv.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream(stderr) << "无法写入原始数据文件\n";
        return 1;
    }
    QTextStream csv(&rawCsv);
    csv << "dataset,scenario,mode,rep,elapsed_us,queries,rows,result_hash\n";

    for (const Scenario &sc : scenarios) {
        // LIKE '%x%' 需要把通配符拼进参数，这里与程序中实际写法一致
        const bool isContains = (sc.name == QStringLiteral("title_contains"));
        std::vector<Sample> prepared;
        if (isContains) {
            for (const Sample &s : *sc.samples)
                prepared.push_back({QStringLiteral("%%%1%%").arg(s.key), s.hit});
        } else {
            prepared = *sc.samples;
        }
        if (prepared.empty()) {
            out << QStringLiteral("[跳过] %1：无可用样本\n").arg(sc.name);
            continue;
        }

        QJsonObject entry;
        entry.insert(QStringLiteral("scenario"), sc.name);
        entry.insert(QStringLiteral("sql"), sc.sql);
        entry.insert(QStringLiteral("index"), sc.indexName.isEmpty() ? QStringLiteral("(无普通索引可加)")
                                                                   : sc.indexName);

        ScenarioOutcome withIdx, withoutIdx;

        if (!setMode(conn, true, &error) || !setMode(conn, false, &error)) {
            QTextStream(stderr) << "切换索引模式失败：" << error << "\n";
            return 1;
        }
        // 无索引
        withoutIdx = measure(conn, sc.sql, prepared, warmup, reps);
        withoutIdx.plan = explainPlan(conn, sc.sql, {prepared.front().key});
        for (int i = 0; i < withoutIdx.rawUs.size(); ++i) {
            csv << QStringLiteral("%1,%2,no_index,%3,%4,%5,%6,%7\n")
                       .arg(dataset, sc.name).arg(i)
                       .arg(withoutIdx.rawUs.at(i), 0, 'f', 1)
                       .arg(prepared.size())
                       .arg(withoutIdx.lastRowCount)
                       .arg(withoutIdx.lastHash);
        }

        // 有索引
        if (!setMode(conn, true, &error)) {
            QTextStream(stderr) << "恢复索引失败：" << error << "\n";
            return 1;
        }
        withIdx = measure(conn, sc.sql, prepared, warmup, reps);
        withIdx.plan = explainPlan(conn, sc.sql, {prepared.front().key});
        for (int i = 0; i < withIdx.rawUs.size(); ++i) {
            csv << QStringLiteral("%1,%2,indexed,%3,%4,%5,%6,%7\n")
                       .arg(dataset, sc.name).arg(i)
                       .arg(withIdx.rawUs.at(i), 0, 'f', 1)
                       .arg(prepared.size())
                       .arg(withIdx.lastRowCount)
                       .arg(withIdx.lastHash);
        }

        const double queriesPerRep = static_cast<double>(prepared.size());
        const bool identical = (withIdx.lastHash == withoutIdx.lastHash)
                            && (withIdx.lastRowCount == withoutIdx.lastRowCount);

        QJsonObject withObj, withoutObj;
        auto fill = [queriesPerRep](QJsonObject &obj, const ScenarioOutcome &o) {
            obj.insert(QStringLiteral("mean_us_per_query"),  o.stat.meanUs / queriesPerRep);
            obj.insert(QStringLiteral("median_us_per_query"), o.stat.medianUs / queriesPerRep);
            obj.insert(QStringLiteral("p95_us_per_query"),   o.stat.p95Us / queriesPerRep);
            obj.insert(QStringLiteral("mean_us_per_rep"),    o.stat.meanUs);
            obj.insert(QStringLiteral("rows_per_rep"),       o.lastRowCount);
            obj.insert(QStringLiteral("hash"), QString::number(o.lastHash));
        };
        fill(withObj, withIdx);
        fill(withoutObj, withoutIdx);
        withObj.insert(QStringLiteral("plan"), withIdx.plan);
        withoutObj.insert(QStringLiteral("plan"), withoutIdx.plan);

        entry.insert(QStringLiteral("indexed"), withObj);
        entry.insert(QStringLiteral("no_index"), withoutObj);
        entry.insert(QStringLiteral("results_identical"), identical);
        // 加速比 = 无索引耗时 / 有索引耗时，>1 表示索引带来提速
        entry.insert(QStringLiteral("speedup_median"),
                     withIdx.stat.medianUs > 0
                         ? withoutIdx.stat.medianUs / withIdx.stat.medianUs
                         : 0.0);

        out << QStringLiteral("%1\n").arg(sc.name);
        out << QStringLiteral("  无索引  中位数 %1 µs/次   平均 %2 µs/次   P95 %3 µs/次   %4\n")
                   .arg(withoutIdx.stat.medianUs / queriesPerRep, 0, 'f', 2)
                   .arg(withoutIdx.stat.meanUs / queriesPerRep, 0, 'f', 2)
                   .arg(withoutIdx.stat.p95Us / queriesPerRep, 0, 'f', 2)
                   .arg(withoutIdx.plan);
        out << QStringLiteral("  有索引  中位数 %1 µs/次   平均 %2 µs/次   P95 %3 µs/次   %4\n")
                   .arg(withIdx.stat.medianUs / queriesPerRep, 0, 'f', 2)
                   .arg(withIdx.stat.meanUs / queriesPerRep, 0, 'f', 2)
                   .arg(withIdx.stat.p95Us / queriesPerRep, 0, 'f', 2)
                   .arg(withIdx.plan);
        out << QStringLiteral("  结果一致：%1   中位数加速比：%2×\n\n")
                   .arg(identical ? QStringLiteral("是") : QStringLiteral("否"))
                   .arg(entry.value(QStringLiteral("speedup_median")).toDouble(), 0, 'f', 2);

        scenarioResults.append(entry);
    }

    // -----------------------------------------------------------------------
    // 索引构建耗时（不计入单次查询耗时）
    // -----------------------------------------------------------------------
    QJsonObject buildCost;
    out << QStringLiteral("索引构建耗时：\n");
    for (const auto &pair : lib::Database::auxiliaryIndexes()) {
        QString err;
        lib::Database::setIndexEnabled(conn, pair.first, false, &err);
        QElapsedTimer t;
        t.start();
        const bool ok = lib::Database::setIndexEnabled(conn, pair.first, true, &err);
        const double ms = static_cast<double>(t.nsecsElapsed()) / 1e6;
        if (ok) {
            buildCost.insert(pair.first, ms);
            out << QStringLiteral("  %1  %2 ms\n").arg(pair.first).arg(ms, 0, 'f', 1);
        } else {
            out << QStringLiteral("  %1  失败：%2\n").arg(pair.first, err);
        }
    }

    // -----------------------------------------------------------------------
    // 写入成本：有索引 / 无索引下批量插入
    // -----------------------------------------------------------------------
    QJsonObject writeCost;
    {
        const int rows = 20000;
        auto insertRows = [&](int n) {
            QElapsedTimer t;
            t.start();
            QSqlQuery ins(conn);
            ins.prepare(QStringLiteral("INSERT INTO __bench_write(payload, n) VALUES(?, ?)"));
            conn.transaction();
            for (int i = 0; i < n; ++i) {
                ins.addBindValue(QStringLiteral("payload-%1-abcdefghijklmnopqrstuvwxyz").arg(i));
                ins.addBindValue(i);
                ins.exec();
            }
            conn.commit();
            return static_cast<double>(t.nsecsElapsed()) / 1e6;
        };

        QSqlQuery setup(conn);
        setup.exec(QStringLiteral("DROP TABLE IF EXISTS __bench_write"));
        setup.exec(QStringLiteral("CREATE TABLE __bench_write(payload TEXT, n INTEGER)"));
        const double plainMs = insertRows(rows);

        setup.exec(QStringLiteral("DELETE FROM __bench_write"));
        setup.exec(QStringLiteral("CREATE INDEX __bench_write_idx ON __bench_write(payload)"));
        const double indexedMs = insertRows(rows);
        setup.exec(QStringLiteral("DROP TABLE __bench_write"));

        writeCost.insert(QStringLiteral("rows"), rows);
        writeCost.insert(QStringLiteral("plain_ms"), plainMs);
        writeCost.insert(QStringLiteral("with_index_ms"), indexedMs);
        writeCost.insert(QStringLiteral("overhead_ratio"), plainMs > 0 ? indexedMs / plainMs : 0.0);

        out << QStringLiteral("\n写入成本（%1 行）：无索引 %2 ms，有索引 %3 ms，比值 %4×\n")
                   .arg(rows)
                   .arg(plainMs, 0, 'f', 1)
                   .arg(indexedMs, 0, 'f', 1)
                   .arg(plainMs > 0 ? indexedMs / plainMs : 0.0, 0, 'f', 2);
    }

    rawCsv.close();

    // -----------------------------------------------------------------------
    // 汇总输出
    // -----------------------------------------------------------------------
    QJsonObject root;
    root.insert(QStringLiteral("dataset"), dataset);
    root.insert(QStringLiteral("seed"), QString::number(seed));
    root.insert(QStringLiteral("reps"), reps);
    root.insert(QStringLiteral("warmup"), warmup);
    root.insert(QStringLiteral("samples_per_group"), samplesN);
    root.insert(QStringLiteral("cards"), QJsonObject{
        {QStringLiteral("books"), bookRows},
        {QStringLiteral("readers"), readerRows},
        {QStringLiteral("loans"), loanRows}});
    root.insert(QStringLiteral("environment"), collectEnvironment());
    root.insert(QStringLiteral("scenarios"), scenarioResults);
    root.insert(QStringLiteral("index_build_ms"), buildCost);
    root.insert(QStringLiteral("write_cost"), writeCost);

    const QString jsonPath = QDir(outDir).filePath(QStringLiteral("summary-%1.json").arg(dataset));
    QFile jsonFile(jsonPath);
    if (jsonFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        jsonFile.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        jsonFile.close();
    }

    out << QStringLiteral("\n原始数据：%1\n汇总结果：%2\n")
               .arg(rawCsv.fileName(), jsonPath);
    return 0;
}
