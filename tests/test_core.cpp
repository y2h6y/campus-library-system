#include "library/Database.h"
#include "library/LibraryService.h"

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace lib;

namespace {

/// 每个用例使用独立的内存数据库，互不影响
struct Fixture {
    std::unique_ptr<Database> db;
    std::unique_ptr<LibraryService> service;
    qint64 bookA = 0;      // 3 册
    qint64 bookB = 0;      // 0 册（用于库存不足）
    qint64 bookC = 0;      // 2 册，未被借出
    qint64 readerA = 0;
    qint64 readerB = 0;
    qint64 readerFrozen = 0;
};

std::unique_ptr<Fixture> makeFixture(int index)
{
    auto f = std::make_unique<Fixture>();
    f->db = std::make_unique<Database>(QStringLiteral("test-%1").arg(index));
    QString error;
    if (!f->db->open(QStringLiteral(":memory:"), &error))
        return nullptr;
    f->service = std::make_unique<LibraryService>(*f->db);

    auto addBook = [&](const QString &isbn, const QString &title, int copies) {
        Book b;
        b.isbn = isbn;
        b.title = title;
        b.totalCopies = copies;
        b.availableCopies = copies;
        OperationResult r = f->service->addBook(b);
        Q_ASSERT(r.ok);
        return b.id;
    };

    auto addReader = [&](const QString &no, const QString &name, const QString &status) {
        Reader r;
        r.readerNo = no;
        r.name = name;
        r.type = QStringLiteral("学生");
        r.status = status;
        OperationResult res = f->service->addReader(r);
        Q_ASSERT(res.ok);
        return r.id;
    };

    f->bookA = addBook(QStringLiteral("9780000000001"), QStringLiteral("编译器构造"), 3);
    f->bookB = addBook(QStringLiteral("9780000000002"), QStringLiteral("无库存图书"), 0);
    f->bookC = addBook(QStringLiteral("9780000000003"), QStringLiteral("数据结构教程"), 2);
    f->readerA = addReader(QStringLiteral("S0001"), QStringLiteral("读者甲"), Reader::statusActive());
    f->readerB = addReader(QStringLiteral("S0002"), QStringLiteral("读者乙"), Reader::statusActive());
    f->readerFrozen = addReader(QStringLiteral("S0003"), QStringLiteral("冻结读者"), Reader::statusFrozen());
    return f;
}

int stockOf(Database &db, qint64 bookId)
{
    QSqlQuery q(db.db());
    q.prepare(QStringLiteral("SELECT available_copies FROM books WHERE id = ?"));
    q.addBindValue(bookId);
    if (q.exec() && q.next())
        return q.value(0).toInt();
    return -1;
}

qint64 count(Database &db, const QString &table)
{
    QSqlQuery q(db.db());
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table)) && q.next())
        return q.value(0).toLongLong();
    return -1;
}

} // namespace

class CoreTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void bookInsertValidation();
    void duplicateIsbnRejected();
    void bookStockConstraint();
    void borrowDecrementsStock();
    void borrowWithoutStockRejected();
    void duplicateBorrowRejected();
    void frozenReaderRejected();
    void returnRestoresStockOnce();
    void faultInjectionAfterStockRollsBack();
    void faultInjectionBeforeCommitRollsBack();
    void returnFaultRollsBackState();
    void deleteProtectionWithActiveLoan();
    void frozenReaderHasNoLoansButCanBeDeleted();
    void searchByKeyword();
    void readerLoanHistory();

private:
    std::unique_ptr<Fixture> m_f;
    int m_counter = 0;
};

void CoreTest::init()
{
    m_f = makeFixture(++m_counter);
    QVERIFY2(m_f != nullptr, "无法建立测试数据库");
}

void CoreTest::cleanup()
{
    m_f.reset();
}

void CoreTest::bookInsertValidation()
{
    Book invalid;
    invalid.isbn.clear();
    invalid.title = QStringLiteral("缺少 ISBN");
    invalid.totalCopies = 1;
    QVERIFY(!m_f->service->addBook(invalid).ok);

    Book negative;
    negative.isbn = QStringLiteral("9780000000099");
    negative.title = QStringLiteral("负册数");
    negative.totalCopies = -1;
    QVERIFY(!m_f->service->addBook(negative).ok);

    Book good;
    good.isbn = QStringLiteral("9780000000098");
    good.title = QStringLiteral("合法图书");
    good.totalCopies = 2;
    OperationResult r = m_f->service->addBook(good);
    QVERIFY(r.ok);
    QCOMPARE(stockOf(*m_f->db, good.id), 2); // 新书默认全部可借
}

void CoreTest::duplicateIsbnRejected()
{
    Book dup;
    dup.isbn = QStringLiteral("9780000000001");
    dup.title = QStringLiteral("重复 ISBN");
    dup.totalCopies = 1;
    OperationResult r = m_f->service->addBook(dup);
    QVERIFY(!r.ok);
    QVERIFY(r.message.contains(QStringLiteral("ISBN")));
}

void CoreTest::bookStockConstraint()
{
    // 数据库层 CHECK：可借册数不得超过总册数
    QSqlQuery q(m_f->db->db());
    q.prepare(QStringLiteral("UPDATE books SET available_copies = total_copies + 1 WHERE id = ?"));
    q.addBindValue(m_f->bookA);
    QVERIFY(!q.exec());
}

void CoreTest::borrowDecrementsStock()
{
    const qint64 loansBefore = count(*m_f->db, QStringLiteral("loans"));
    OperationResult r = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    QVERIFY2(r.ok, qPrintable(r.message));
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), 2);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), loansBefore + 1);
}

void CoreTest::borrowWithoutStockRejected()
{
    OperationResult r = m_f->service->borrowBook(m_f->bookB, m_f->readerA, 30);
    QVERIFY(!r.ok);
    QVERIFY(r.message.contains(QStringLiteral("库存不足")));
    QCOMPARE(stockOf(*m_f->db, m_f->bookB), 0);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 0LL);
}

void CoreTest::duplicateBorrowRejected()
{
    QVERIFY(m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30).ok);
    const int stockAfterFirst = stockOf(*m_f->db, m_f->bookA);
    const qint64 loansAfterFirst = count(*m_f->db, QStringLiteral("loans"));

    OperationResult second = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    QVERIFY(!second.ok);
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), stockAfterFirst);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), loansAfterFirst);
}

void CoreTest::frozenReaderRejected()
{
    OperationResult r = m_f->service->borrowBook(m_f->bookA, m_f->readerFrozen, 30);
    QVERIFY(!r.ok);
    QVERIFY(r.message.contains(QStringLiteral("冻结")));
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), 3);
}

void CoreTest::returnRestoresStockOnce()
{
    OperationResult borrow = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    QVERIFY(borrow.ok);
    const int afterBorrow = stockOf(*m_f->db, m_f->bookA);

    OperationResult first = m_f->service->returnLoan(borrow.id);
    QVERIFY2(first.ok, qPrintable(first.message));
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), afterBorrow + 1);

    OperationResult twice = m_f->service->returnLoan(borrow.id);
    QVERIFY(!twice.ok);
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), afterBorrow + 1);
}

void CoreTest::faultInjectionAfterStockRollsBack()
{
    const int before = stockOf(*m_f->db, m_f->bookA);
    m_f->service->setFaultInjection(FaultPoint::AfterStockUpdate);
    OperationResult r = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    m_f->service->setFaultInjection(FaultPoint::None);

    QVERIFY(!r.ok);
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), before);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 0LL);
}

void CoreTest::faultInjectionBeforeCommitRollsBack()
{
    const int before = stockOf(*m_f->db, m_f->bookA);
    m_f->service->setFaultInjection(FaultPoint::BeforeCommit);
    OperationResult r = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    m_f->service->setFaultInjection(FaultPoint::None);

    QVERIFY(!r.ok);
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), before);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 0LL);
}

void CoreTest::returnFaultRollsBackState()
{
    OperationResult borrow = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    QVERIFY(borrow.ok);
    const int stockBefore = stockOf(*m_f->db, m_f->bookA);

    m_f->service->setFaultInjection(FaultPoint::AfterReturnMarked);
    OperationResult r = m_f->service->returnLoan(borrow.id);
    m_f->service->setFaultInjection(FaultPoint::None);

    QVERIFY(!r.ok);
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), stockBefore);

    QSqlQuery q(m_f->db->db());
    q.prepare(QStringLiteral("SELECT status, return_at FROM loans WHERE id = ?"));
    q.addBindValue(borrow.id);
    QVERIFY(q.exec() && q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("BORROWED"));
    QVERIFY(q.value(1).isNull());
}

void CoreTest::deleteProtectionWithActiveLoan()
{
    OperationResult borrow = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    QVERIFY(borrow.ok);

    QVERIFY(!m_f->service->removeBook(m_f->bookA).ok);
    QVERIFY(!m_f->service->removeReader(m_f->readerA).ok);
    QCOMPARE(count(*m_f->db, QStringLiteral("books")), 3LL);
}

void CoreTest::frozenReaderHasNoLoansButCanBeDeleted()
{
    QVERIFY(m_f->service->removeReader(m_f->readerFrozen).ok);
    QCOMPARE(count(*m_f->db, QStringLiteral("readers")), 2LL);
}

void CoreTest::searchByKeyword()
{
    qint64 total = 0;
    BookFilter f;
    f.keyword = QStringLiteral("编译器");
    QVector<Book> hits = m_f->service->searchBooks(f, &total);
    QCOMPARE(hits.size(), 1);
    QCOMPARE(total, 1LL);

    BookFilter empty;
    empty.limit = 100;
    QVERIFY(m_f->service->searchBooks(empty).size() == 3);

    BookFilter onlyAvailable;
    onlyAvailable.onlyAvailable = true;
    // bookB 有 0 册，应被过滤掉
    QVERIFY(m_f->service->searchBooks(onlyAvailable).size() == 2);
}

void CoreTest::readerLoanHistory()
{
    QVERIFY(m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30).ok);
    QVERIFY(m_f->service->borrowBook(m_f->bookC, m_f->readerA, 30).ok);
    OperationResult borrow = m_f->service->borrowBook(m_f->bookA, m_f->readerB, 30);
    QVERIFY(borrow.ok);
    QVERIFY(m_f->service->returnLoan(borrow.id).ok);

    const QVector<Loan> historyA = m_f->service->readerLoans(m_f->readerA);
    QCOMPARE(historyA.size(), 2);
    for (const Loan &l : historyA)
        QVERIFY(l.active());

    const QVector<Loan> historyB = m_f->service->readerLoans(m_f->readerB);
    QCOMPARE(historyB.size(), 1);
    QVERIFY(!historyB.first().active());
}

QTEST_MAIN(CoreTest)
#include "test_core.moc"
