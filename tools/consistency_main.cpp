/**
 * 一致性 / 事务回滚验证
 *
 * 在受控数据集上逐项验证：
 *   正常借还、库存不足、重复提交、重复归还、事务中途失败后的回滚、
 *   有未归还记录时的删除保护，以及全局不变量巡检。
 *
 * 每一步结束后都重新读取数据库，核对库存与借阅记录是否一致。
 *
 * 用法：lib-consistency [--verbose]
 * 退出码：0 表示全部通过，1 表示存在失败项。
 */
#include "library/Database.h"
#include "library/LibraryService.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTextStream>
#include <QVariant>

#include <cstdio>

using lib::Book;
using lib::Database;
using lib::FaultPoint;
using lib::LibraryService;
using lib::OperationResult;
using lib::Reader;

namespace {

int g_passed = 0;
int g_failed = 0;
bool g_verbose = false;
QTextStream g_out(stdout);
QTextStream g_err(stderr);

void check(const QString &name, bool condition, const QString &detail = QString())
{
    if (condition) {
        ++g_passed;
        g_out << QStringLiteral("  [通过] %1\n").arg(name);
    } else {
        ++g_failed;
        g_out << QStringLiteral("  [失败] %1").arg(name);
        if (!detail.isEmpty())
            g_out << QStringLiteral(" —— %1").arg(detail);
        g_out << "\n";
    }
    g_out.flush();
}

/// 读取某本图书的可借册数
int stockOf(QSqlDatabase &db, qint64 bookId)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT available_copies FROM books WHERE id = ?"));
    q.addBindValue(bookId);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return -1;
}

qint64 activeLoanRows(QSqlDatabase &db, qint64 bookId = -1)
{
    QSqlQuery q(db);
    if (bookId > 0) {
        q.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE book_id = ? AND return_at IS NULL"));
        q.addBindValue(bookId);
    } else {
        q.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE return_at IS NULL"));
    }
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return -1;
}

qint64 loanRows(QSqlDatabase &db)
{
    QSqlQuery q(db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM loans")) && q.next())
        return q.value(0).toLongLong();
    return -1;
}

/**
 * 全局不变量：
 *   1) 0 <= available_copies <= total_copies
 *   2) available_copies == total_copies - 该书的在借记录数
 *   3) 同一 (读者, 图书) 不允许存在两条未归还记录
 *   4) 状态与归还时间相互吻合
 */
QString checkInvariants(QSqlDatabase &db)
{
    QSqlQuery q(db);
    if (q.exec(QStringLiteral(
            "SELECT id, title, total_copies, available_copies FROM books "
            "WHERE available_copies < 0 OR available_copies > total_copies"))) {
        if (q.next())
            return QStringLiteral("图书 #%1《%2》库存越界：可借 %3 / 总 %4")
                .arg(q.value(0).toInt()).arg(q.value(1).toString())
                .arg(q.value(3).toInt()).arg(q.value(2).toInt());
    }

    QSqlQuery q2(db);
    if (q2.exec(QStringLiteral(
            "SELECT b.id, b.title, b.total_copies, b.available_copies, COUNT(l.id) AS active "
            "FROM books b LEFT JOIN loans l ON l.book_id = b.id AND l.return_at IS NULL "
            "GROUP BY b.id "
            "HAVING b.available_copies <> b.total_copies - COUNT(l.id)"))) {
        if (q2.next())
            return QStringLiteral("图书 #%1《%2》库存与在借记录不符：可借 %3，总册 %4，在借 %5")
                .arg(q2.value(0).toInt()).arg(q2.value(1).toString())
                .arg(q2.value(3).toInt()).arg(q2.value(2).toInt()).arg(q2.value(4).toInt());
    }

    QSqlQuery q3(db);
    if (q3.exec(QStringLiteral(
            "SELECT reader_id, book_id, COUNT(*) FROM loans WHERE return_at IS NULL "
            "GROUP BY reader_id, book_id HAVING COUNT(*) > 1"))) {
        if (q3.next())
            return QStringLiteral("读者 #%1 对图书 #%2 存在多条未归还记录")
                .arg(q3.value(0).toInt()).arg(q3.value(1).toInt());
    }

    QSqlQuery q4(db);
    if (q4.exec(QStringLiteral(
            "SELECT COUNT(*) FROM loans "
            "WHERE (status = 'BORROWED' AND return_at IS NOT NULL) "
            "   OR (status = 'RETURNED' AND return_at IS NULL)")) && q4.next()) {
        if (q4.value(0).toLongLong() != 0)
            return QStringLiteral("存在状态与归还时间不一致的记录 %1 条").arg(q4.value(0).toLongLong());
    }
    return QString();
}

/// 建立干净的测试数据集，返回各实体主键
struct Fixture {
    qint64 bookA = 0;      ///< 3 册
    qint64 bookB = 0;      ///< 1 册，用于库存不足
    qint64 readerOK = 0;
    qint64 reader2 = 0;
    qint64 readerFrozen = 0;
};

Fixture seedData(LibraryService &service)
{
    Fixture f;
    auto report = [](const lib::OperationResult &r, const QString &what) {
        if (!r.ok)
            g_out << QStringLiteral("  [种子数据错误] %1：%2\n").arg(what, r.message);
    };

    Book a;
    a.isbn = QStringLiteral("9780000000001");
    a.title = QStringLiteral("编译器构造");
    a.author = QStringLiteral("测试作者");
    a.category = QStringLiteral("计算机");
    a.totalCopies = 3;
    a.availableCopies = 3;
    report(service.addBook(a), QStringLiteral("图书 A"));
    f.bookA = a.id;

    Book b;
    b.isbn = QStringLiteral("9780000000002");
    b.title = QStringLiteral("仅存一册的书");
    b.author = QStringLiteral("测试作者");
    b.category = QStringLiteral("文学");
    b.totalCopies = 1;
    b.availableCopies = 1;
    report(service.addBook(b), QStringLiteral("图书 B"));
    f.bookB = b.id;

    Reader r1;
    r1.readerNo = QStringLiteral("S00000001");
    r1.name = QStringLiteral("读者甲");
    r1.type = QStringLiteral("学生");
    r1.department = QStringLiteral("计算机科学与技术学院");
    report(service.addReader(r1), QStringLiteral("读者甲"));
    f.readerOK = r1.id;

    Reader r2;
    r2.readerNo = QStringLiteral("S00000002");
    r2.name = QStringLiteral("读者乙");
    r2.type = QStringLiteral("学生");
    r2.department = QStringLiteral("软件学院");
    report(service.addReader(r2), QStringLiteral("读者乙"));
    f.reader2 = r2.id;

    Reader r3;
    r3.readerNo = QStringLiteral("S00000003");
    r3.name = QStringLiteral("冻结读者");
    r3.type = QStringLiteral("教师");
    r3.department = QStringLiteral("历史学院");
    r3.status = Reader::statusFrozen();
    report(service.addReader(r3), QStringLiteral("冻结读者"));
    f.readerFrozen = r3.id;

    return f;
}

void section(const QString &title)
{
    g_out << QStringLiteral("\n== %1 ==\n").arg(title);
    g_out.flush();
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("lib-consistency"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("借还流程与事务回滚的一致性验证"));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("verbose"), QStringLiteral("输出每一步的详细提示")});
    parser.process(app);
    g_verbose = parser.isSet(QStringLiteral("verbose"));

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        g_err << "无法创建临时目录\n";
        return 1;
    }
    const QString dbPath = QDir(tempDir.path()).filePath(QStringLiteral("consistency.db"));

    Database db(QStringLiteral("consistency"));
    QString error;
    if (!db.open(dbPath, &error)) {
        g_err << "打开数据库失败：" << error << "\n";
        return 1;
    }
    QSqlDatabase &conn = db.db();
    LibraryService service(db);

    g_out << QStringLiteral("校园图书借阅管理系统 —— 一致性验证\n");
    g_out << QStringLiteral("数据库：%1\n").arg(dbPath);

    const Fixture f = seedData(service);
    check(QStringLiteral("测试数据建立成功"),
          f.bookA > 0 && f.bookB > 0 && f.readerOK > 0 && f.reader2 > 0 && f.readerFrozen > 0);

    // -----------------------------------------------------------------------
    section(QStringLiteral("1. 正常借阅与归还"));
    // -----------------------------------------------------------------------
    {
        const int before = stockOf(conn, f.bookA);
        const qint64 loansBefore = loanRows(conn);
        OperationResult r = service.borrowBook(f.bookA, f.readerOK, 30);
        if (g_verbose)
            g_out << QStringLiteral("  借阅返回：%1\n").arg(r.message);
        check(QStringLiteral("借阅请求成功"), r.ok, r.message);
        check(QStringLiteral("库存减 1"), stockOf(conn, f.bookA) == before - 1,
              QStringLiteral("实际 %1，期望 %2").arg(stockOf(conn, f.bookA)).arg(before - 1));
        check(QStringLiteral("新增 1 条在借记录"), loanRows(conn) == loansBefore + 1);

        const qint64 loanId = r.id;
        OperationResult rr = service.returnLoan(loanId);
        if (g_verbose)
            g_out << QStringLiteral("  归还返回：%1\n").arg(rr.message);
        check(QStringLiteral("归还请求成功"), rr.ok, rr.message);
        check(QStringLiteral("库存恢复为原值"), stockOf(conn, f.bookA) == before,
              QStringLiteral("实际 %1，期望 %2").arg(stockOf(conn, f.bookA)).arg(before));
        check(QStringLiteral("在借记录归零"), activeLoanRows(conn, f.bookA) == 0);
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("2. 库存不足时拒绝借阅"));
    // -----------------------------------------------------------------------
    {
        // 先把 B 的唯一一册借出，制造库存为 0 的状态
        OperationResult first = service.borrowBook(f.bookB, f.readerOK, 30);
        check(QStringLiteral("首次借阅成功"), first.ok, first.message);
        check(QStringLiteral("库存降为 0"), stockOf(conn, f.bookB) == 0);

        const qint64 loansBefore = loanRows(conn);
        OperationResult second = service.borrowBook(f.bookB, f.reader2, 30);
        check(QStringLiteral("库存不足时借阅被拒绝"), !second.ok, second.message);
        check(QStringLiteral("拒绝后未产生新记录"), loanRows(conn) == loansBefore);
        check(QStringLiteral("库存保持 0"), stockOf(conn, f.bookB) == 0);
        check(QStringLiteral("拒绝提示包含“库存不足”"),
              second.message.contains(QStringLiteral("库存不足")), second.message);
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("3. 重复提交（同一读者重复借同一本书）"));
    // -----------------------------------------------------------------------
    {
        OperationResult r1 = service.borrowBook(f.bookA, f.readerOK, 30);
        check(QStringLiteral("第一次借阅成功"), r1.ok, r1.message);
        const qint64 loansBefore = loanRows(conn);
        const int stockBefore = stockOf(conn, f.bookA);

        OperationResult r2 = service.borrowBook(f.bookA, f.readerOK, 30);
        check(QStringLiteral("重复借阅被拒绝"), !r2.ok, r2.message);
        check(QStringLiteral("重复请求未新增记录"), loanRows(conn) == loansBefore);
        check(QStringLiteral("重复请求未重复扣减库存"), stockOf(conn, f.bookA) == stockBefore);
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("4. 冻结读者不允许借阅"));
    // -----------------------------------------------------------------------
    {
        const qint64 loansBefore = loanRows(conn);
        OperationResult r = service.borrowBook(f.bookA, f.readerFrozen, 30);
        check(QStringLiteral("冻结读者借阅被拒绝"), !r.ok, r.message);
        check(QStringLiteral("未产生借阅记录"), loanRows(conn) == loansBefore);
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("5. 事务中途失败：库存更新后触发失败 → 回滚"));
    // -----------------------------------------------------------------------
    {
        const int before = stockOf(conn, f.bookA);
        const qint64 loansBefore = loanRows(conn);
        service.setFaultInjection(FaultPoint::AfterStockUpdate);
        OperationResult r = service.borrowBook(f.bookA, f.reader2, 30);
        service.setFaultInjection(FaultPoint::None);
        if (g_verbose)
            g_out << QStringLiteral("  返回：%1\n").arg(r.message);
        check(QStringLiteral("借阅因故障失败"), !r.ok);
        check(QStringLiteral("库存已回滚（未被扣减）"), stockOf(conn, f.bookA) == before,
              QStringLiteral("实际 %1，期望 %2").arg(stockOf(conn, f.bookA)).arg(before));
        check(QStringLiteral("未留下借阅记录"), loanRows(conn) == loansBefore);
        check(QStringLiteral("不变量校验通过（回滚后）"), checkInvariants(conn).isEmpty(),
              checkInvariants(conn));
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("6. 事务中途失败：记录已写入、提交前失败 → 回滚"));
    // -----------------------------------------------------------------------
    {
        const int before = stockOf(conn, f.bookA);
        const qint64 loansBefore = loanRows(conn);
        service.setFaultInjection(FaultPoint::BeforeCommit);
        OperationResult r = service.borrowBook(f.bookA, f.reader2, 30);
        service.setFaultInjection(FaultPoint::None);
        if (g_verbose)
            g_out << QStringLiteral("  返回：%1\n").arg(r.message);
        check(QStringLiteral("借阅因故障失败"), !r.ok);
        check(QStringLiteral("库存已回滚"), stockOf(conn, f.bookA) == before,
              QStringLiteral("实际 %1，期望 %2").arg(stockOf(conn, f.bookA)).arg(before));
        check(QStringLiteral("已写入的记录被回滚"), loanRows(conn) == loansBefore);
        check(QStringLiteral("不变量校验通过（回滚后）"), checkInvariants(conn).isEmpty(),
              checkInvariants(conn));
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("7. 重复归还：库存只恢复一次"));
    // -----------------------------------------------------------------------
    {
        // 第 2 步把 B 的唯一一册借给了读者甲，先正常归还以恢复库存
        {
            QSqlQuery q(conn);
            q.prepare(QStringLiteral("SELECT id FROM loans WHERE book_id = ? AND return_at IS NULL"));
            q.addBindValue(f.bookB);
            if (q.exec() && q.next()) {
                OperationResult cleanup = service.returnLoan(q.value(0).toLongLong());
                check(QStringLiteral("归还第 2 步借出的图书，恢复库存"), cleanup.ok, cleanup.message);
            }
        }

        OperationResult borrow = service.borrowBook(f.bookB, f.reader2, 30);
        check(QStringLiteral("为归还测试重新借出一册"), borrow.ok, borrow.message);
        const int afterBorrow = stockOf(conn, f.bookB);

        OperationResult r1 = service.returnLoan(borrow.id);
        check(QStringLiteral("第一次归还成功"), r1.ok, r1.message);
        const int afterFirstReturn = stockOf(conn, f.bookB);
        check(QStringLiteral("库存恢复 1 册"), afterFirstReturn == afterBorrow + 1);

        OperationResult r2 = service.returnLoan(borrow.id);
        check(QStringLiteral("重复归还被拒绝"), !r2.ok, r2.message);
        check(QStringLiteral("库存未被重复增加"), stockOf(conn, f.bookB) == afterFirstReturn,
              QStringLiteral("实际 %1，期望 %2").arg(stockOf(conn, f.bookB)).arg(afterFirstReturn));
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("8. 归还事务中途失败：状态与库存同时回滚"));
    // -----------------------------------------------------------------------
    {
        OperationResult borrow = service.borrowBook(f.bookA, f.reader2, 30);
        check(QStringLiteral("借出一册用于归还故障测试"), borrow.ok, borrow.message);
        const int stockBefore = stockOf(conn, f.bookA);

        service.setFaultInjection(FaultPoint::AfterReturnMarked);
        OperationResult r = service.returnLoan(borrow.id);
        service.setFaultInjection(FaultPoint::None);
        if (g_verbose)
            g_out << QStringLiteral("  返回：%1\n").arg(r.message);
        check(QStringLiteral("归还因故障失败"), !r.ok);
        check(QStringLiteral("库存未恢复（事务回滚）"), stockOf(conn, f.bookA) == stockBefore);

        QSqlQuery q(conn);
        q.prepare(QStringLiteral("SELECT return_at, status FROM loans WHERE id = ?"));
        q.addBindValue(borrow.id);
        bool stillActive = false;
        if (q.exec() && q.next())
            stillActive = q.value(0).isNull() && q.value(1).toString() == QStringLiteral("BORROWED");
        check(QStringLiteral("记录仍为在借状态（状态更新已回滚）"), stillActive);
        check(QStringLiteral("不变量校验通过（回滚后）"), checkInvariants(conn).isEmpty(),
              checkInvariants(conn));

        // 清理：正常归还
        OperationResult cleanup = service.returnLoan(borrow.id);
        check(QStringLiteral("故障解除后可正常归还"), cleanup.ok, cleanup.message);
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("9. 有未归还记录时禁止删除"));
    // -----------------------------------------------------------------------
    {
        // 步骤 3 中读者甲借了 A 且尚未归还，这里直接验证删除保护
        check(QStringLiteral("存在未归还记录的前提成立"), activeLoanRows(conn, f.bookA) > 0);

        OperationResult delBook = service.removeBook(f.bookA);
        check(QStringLiteral("有未归还记录的图书不允许删除"), !delBook.ok, delBook.message);

        OperationResult delReader = service.removeReader(f.readerOK);
        check(QStringLiteral("有未归还记录的读者不允许删除"), !delReader.ok, delReader.message);

        OperationResult delReader2 = service.removeReader(f.readerFrozen);
        check(QStringLiteral("无未归还记录的读者可以删除"), delReader2.ok, delReader2.message);
    }

    // -----------------------------------------------------------------------
    section(QStringLiteral("10. 全局不变量巡检"));
    // -----------------------------------------------------------------------
    {
        const QString problem = checkInvariants(conn);
        check(QStringLiteral("库存与在借记录完全一致"), problem.isEmpty(), problem);

        const lib::StatsSnapshot s = service.stats();
        check(QStringLiteral("可借册数不为负"), s.availableCopies >= 0);
        check(QStringLiteral("可借册数不超过馆藏总数"), s.availableCopies <= s.totalCopies);
        if (g_verbose) {
            g_out << QStringLiteral("  统计：种数 %1，总册 %2，可借 %3，在借 %4，逾期 %5\n")
                         .arg(s.totalBookTitles).arg(s.totalCopies)
                         .arg(s.availableCopies).arg(s.activeLoans).arg(s.overdueLoans);
        }
    }

    // -----------------------------------------------------------------------
    g_out << QStringLiteral("\n----------------------------------------\n");
    g_out << QStringLiteral("通过 %1 项，失败 %2 项\n").arg(g_passed).arg(g_failed);
    g_out << QStringLiteral("结论：%1\n")
                 .arg(g_failed == 0 ? QStringLiteral("全部一致性检查通过")
                                    : QStringLiteral("存在失败项，请检查上述输出"));
    g_out.flush();
    return g_failed == 0 ? 0 : 1;
}
