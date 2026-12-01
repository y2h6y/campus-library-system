/**
 * 测试数据生成器
 *
 * 使用固定随机种子生成可复现的图书、读者与借阅记录，全部为合成数据，
 * 不含任何真实个人信息。
 *
 * 用法：
 *   lib-datagen --db data/library-100k.db --books 100000 --readers 25000 --seed 20261116
 */
#include "library/Database.h"
#include "library/Entities.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTextStream>

#include <random>

namespace {

const QString kTimeFormat = QStringLiteral("yyyy-MM-dd HH:mm:ss");

const char *kPrefixes[]   = {"计算机", "数学", "物理", "文学", "历史", "哲学", "经济", "管理", "艺术", "教育"};
const char *kSubjects[]   = {"原理", "导论", "教程", "实践", "分析", "方法", "基础", "案例", "研究", "通论"};
const char *kCategories[] = {"计算机", "数学", "物理", "文学", "历史", "哲学", "经济", "管理", "艺术", "教育"};
const char *kPublishers[] = {"机械工业出版社", "清华大学出版社", "人民邮电出版社", "科学出版社",
                             "商务印书馆", "高等教育出版社", "中信出版社", "电子工业出版社",
                             "北京大学出版社", "人民文学出版社", "上海译文出版社", "社科文献出版社"};
const char *kSurnames[]   = {"张", "王", "李", "赵", "刘", "陈", "杨", "黄", "周", "吴",
                             "徐", "孙", "马", "朱", "胡", "郭", "何", "高", "林", "罗"};
const char *kGivenNames[] = {"伟", "芳", "娜", "敏", "静", "强", "磊", "洋", "艳", "勇",
                             "军", "杰", "娟", "涛", "明", "超", "秀英", "丽", "磊", "晨"};
const char *kDepartments[] = {"计算机科学与技术学院", "软件学院", "数学学院", "物理学院",
                              "文学院", "历史学院", "经济管理学院", "艺术学院"};

QString makeTitle(std::mt19937_64 &rng)
{
    std::uniform_int_distribution<int> p(0, 9), s(0, 9), serial(0, 2999);
    return QStringLiteral("%1%2研究 %3")
        .arg(QString::fromUtf8(kPrefixes[p(rng)]),
             QString::fromUtf8(kSubjects[s(rng)]))
        .arg(serial(rng), 4, 10, QLatin1Char('0'));
}

QString makeIsbn(qint64 index)
{
    return QStringLiteral("978%1").arg(index + 1, 10, 10, QLatin1Char('0'));
}

QString makeName(std::mt19937_64 &rng)
{
    std::uniform_int_distribution<int> a(0, 19), b(0, 19);
    return QString::fromUtf8(kSurnames[a(rng)]) + QString::fromUtf8(kGivenNames[b(rng)]);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("lib-datagen"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("生成可复现的图书借阅测试数据"));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("db"), QStringLiteral("目标数据库文件"), QStringLiteral("path")});
    parser.addOption({QStringLiteral("books"), QStringLiteral("图书记录数（默认 1000）"), QStringLiteral("n"), QStringLiteral("1000")});
    parser.addOption({QStringLiteral("readers"), QStringLiteral("读者记录数（默认 books/4）"), QStringLiteral("n")});
    parser.addOption({QStringLiteral("loans"), QStringLiteral("借阅记录数（默认 readers*2）"), QStringLiteral("n")});
    parser.addOption({QStringLiteral("seed"), QStringLiteral("随机种子（默认 20261116）"), QStringLiteral("n"), QStringLiteral("20261116")});
    parser.addOption({QStringLiteral("force"), QStringLiteral("若目标文件已存在则删除重建")});
    parser.process(app);

    const QString dbPath = parser.value(QStringLiteral("db"));
    if (dbPath.isEmpty()) {
        QTextStream(stderr) << "错误：必须用 --db 指定数据库文件\n";
        return 2;
    }
    const qint64 bookCount = parser.value(QStringLiteral("books")).toLongLong();
    const qint64 readerCount = parser.value(QStringLiteral("readers")).toLongLong() > 0
                                   ? parser.value(QStringLiteral("readers")).toLongLong()
                                   : qMax<qint64>(100, bookCount / 4);
    const qint64 loanCount = parser.value(QStringLiteral("loans")).toLongLong() > 0
                                 ? parser.value(QStringLiteral("loans")).toLongLong()
                                 : qMax<qint64>(100, readerCount * 2);
    const quint64 seed = parser.value(QStringLiteral("seed")).toULongLong();

    if (QFile::exists(dbPath)) {
        if (!parser.isSet(QStringLiteral("force"))) {
            QTextStream(stderr) << "错误：目标文件已存在，如需覆盖请加 --force\n";
            return 2;
        }
        QFile::remove(dbPath);
        QFile::remove(dbPath + QStringLiteral("-wal"));
        QFile::remove(dbPath + QStringLiteral("-shm"));
    }

    lib::Database db(QStringLiteral("datagen"));
    QString error;
    if (!db.open(dbPath, &error)) {
        QTextStream(stderr) << "打开数据库失败：" << error << "\n";
        return 1;
    }

    std::mt19937_64 rng(seed);
    QSqlDatabase &conn = db.db();
    QElapsedTimer timer;
    timer.start();

    // ---------------- 图书 ----------------
    // 导入阶段关闭同步以获得可接受的生成速度，生成完成后恢复
    {
        QSqlQuery pragma(conn);
        pragma.exec(QStringLiteral("PRAGMA synchronous = OFF"));
    }
    if (!conn.transaction()) {
        QTextStream(stderr) << "开启事务失败\n";
        return 1;
    }

    QSqlQuery insertBook(conn);
    insertBook.prepare(QStringLiteral(
        "INSERT INTO books(isbn,title,author,publisher,category,total_copies,available_copies,created_at) "
        "VALUES(?,?,?,?,?,?,?,?)"));

    std::uniform_int_distribution<int> copiesDist(1, 5);
    std::uniform_int_distribution<int> pick(0, 11);
    std::vector<int> copiesOf(static_cast<size_t>(bookCount) + 1, 0);

    const QString createdAt = QStringLiteral("2026-09-01 08:00:00");
    for (qint64 i = 0; i < bookCount; ++i) {
        const int copies = copiesDist(rng);
        copiesOf[static_cast<size_t>(i + 1)] = copies;

        insertBook.addBindValue(makeIsbn(i));
        insertBook.addBindValue(makeTitle(rng));
        insertBook.addBindValue(makeName(rng));
        insertBook.addBindValue(QString::fromUtf8(kPublishers[pick(rng)]));
        insertBook.addBindValue(QString::fromUtf8(kCategories[pick(rng)]));
        insertBook.addBindValue(copies);
        insertBook.addBindValue(copies);
        insertBook.addBindValue(createdAt);
        if (!insertBook.exec()) {
            QTextStream(stderr) << "写入图书失败：" << insertBook.lastError().text() << "\n";
            conn.rollback();
            return 1;
        }
    }

    // ---------------- 读者 ----------------
    QSqlQuery insertReader(conn);
    insertReader.prepare(QStringLiteral(
        "INSERT INTO readers(reader_no,name,type,department,status,created_at) VALUES(?,?,?,?,?,?)"));

    std::uniform_int_distribution<int> typeDist(0, 9);
    std::uniform_int_distribution<int> deptDist(0, 7);
    std::uniform_int_distribution<int> freezeDist(0, 99);

    for (qint64 i = 0; i < readerCount; ++i) {
        const bool isTeacher = typeDist(rng) == 0;
        insertReader.addBindValue(QStringLiteral("%1%2")
                                      .arg(isTeacher ? QStringLiteral("T") : QStringLiteral("S"))
                                      .arg(i + 1, 8, 10, QLatin1Char('0')));
        insertReader.addBindValue(makeName(rng));
        insertReader.addBindValue(isTeacher ? QStringLiteral("教师") : QStringLiteral("学生"));
        insertReader.addBindValue(QString::fromUtf8(kDepartments[deptDist(rng)]));
        insertReader.addBindValue(freezeDist(rng) < 3 ? QStringLiteral("FROZEN")
                                                      : QStringLiteral("ACTIVE"));
        insertReader.addBindValue(createdAt);
        if (!insertReader.exec()) {
            QTextStream(stderr) << "写入读者失败：" << insertReader.lastError().text() << "\n";
            conn.rollback();
            return 1;
        }
    }

    if (!conn.commit()) {
        QTextStream(stderr) << "提交图书/读者失败\n";
        return 1;
    }

    // ---------------- 借阅记录 ----------------
    if (!conn.transaction()) {
        QTextStream(stderr) << "开启借阅事务失败\n";
        return 1;
    }

    QSqlQuery insertLoan(conn);
    insertLoan.prepare(QStringLiteral(
        "INSERT INTO loans(book_id,reader_id,borrow_at,due_at,return_at,status) VALUES(?,?,?,?,?,?)"));
    QSqlQuery updateStock(conn);
    updateStock.prepare(QStringLiteral(
        "UPDATE books SET available_copies = available_copies - 1 WHERE id = ?"));

    std::uniform_int_distribution<qint64> bookDist(1, bookCount);
    std::uniform_int_distribution<qint64> readerDist(1, readerCount);
    std::uniform_int_distribution<int> statusDist(0, 99);
    std::uniform_int_distribution<int> dayDist(0, 200);

    const QDateTime base = QDateTime::fromString(QStringLiteral("2026-09-01 08:00:00"), kTimeFormat);
    qint64 written = 0;
    qint64 attempts = 0;
    const qint64 maxAttempts = loanCount * 20 + 1000;

    while (written < loanCount && attempts < maxAttempts) {
        ++attempts;
        const qint64 bookId = bookDist(rng);
        if (copiesOf[static_cast<size_t>(bookId)] <= 0)
            continue;
        const qint64 readerId = readerDist(rng);

        const QDateTime borrowAt = base.addDays(dayDist(rng)).addSecs(dayDist(rng) * 37);
        const QDateTime dueAt    = borrowAt.addDays(30);
        const bool returned      = statusDist(rng) < 70;
        const QDateTime returnAt = returned ? borrowAt.addDays(dayDist(rng) % 40) : QDateTime();

        insertLoan.addBindValue(bookId);
        insertLoan.addBindValue(readerId);
        insertLoan.addBindValue(borrowAt.toString(kTimeFormat));
        insertLoan.addBindValue(dueAt.toString(kTimeFormat));
        insertLoan.addBindValue(returnAt.isValid() ? returnAt.toString(kTimeFormat) : QVariant());
        insertLoan.addBindValue(returned ? QStringLiteral("RETURNED") : QStringLiteral("BORROWED"));

        if (!insertLoan.exec()) {
            // 唯一约束冲突（同一读者重复在借同一本书）时跳过
            if (insertLoan.lastError().text().contains(QStringLiteral("UNIQUE")))
                continue;
            QTextStream(stderr) << "写入借阅记录失败：" << insertLoan.lastError().text() << "\n";
            conn.rollback();
            return 1;
        }
        ++written;

        if (!returned) {
            copiesOf[static_cast<size_t>(bookId)] -= 1;
            updateStock.addBindValue(bookId);
            if (!updateStock.exec()) {
                QTextStream(stderr) << "更新库存失败\n";
                conn.rollback();
                return 1;
            }
        }
    }

    if (!conn.commit()) {
        QTextStream(stderr) << "提交借阅记录失败\n";
        return 1;
    }

    {
        QSqlQuery pragma(conn);
        pragma.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
        pragma.exec(QStringLiteral("ANALYZE"));
    }

    QTextStream out(stdout);
    out << QStringLiteral("生成完成：books=%1 readers=%2 loans=%3 seed=%4 用时=%5 ms\n")
               .arg(bookCount)
               .arg(readerCount)
               .arg(written)
               .arg(seed)
               .arg(timer.elapsed());
    return 0;
}
