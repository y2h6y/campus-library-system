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

    // ---- 账号与权限 ----
    void adminLogin();
    void readerLoginWithDefaultPassword();
    void loginRejectsBadCredentials();
    void passwordStoredAsHash();
    void readerCannotWrite();
    void readerSeesOnlyOwnData();
    void changePasswordRules();
    void adminResetsReaderPassword();
    void accountFollowsReaderLifecycle();
    void legacyReaderGetsAccountOnLogin();

    // ---- 预约与自助借阅 ----
    void readerSelfBorrow();
    void reservationLifecycle();
    void reservationRules();
    void reservationExpiryAndCancel();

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

// ---------------------------------------------------------------------------
// 账号与权限
// ---------------------------------------------------------------------------
void CoreTest::adminLogin()
{
    // 数据库首次打开时自动创建内置管理员
    OperationResult r = m_f->service->login(UserRepository::defaultAdminUsername(),
                                            UserRepository::defaultAdminPassword());
    QVERIFY2(r.ok, qPrintable(r.message));
    QVERIFY(m_f->service->currentUser().isAdmin());
    QVERIFY(m_f->service->isAdmin());
}

void CoreTest::readerLoginWithDefaultPassword()
{
    // 登记读者时自动创建账号：登录名 = 读者证号，初始密码 123456
    QCOMPARE(UserRepository::defaultReaderPassword(), QStringLiteral("123456"));
    OperationResult r = m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456"));
    QVERIFY2(r.ok, qPrintable(r.message));
    QVERIFY(m_f->service->currentUser().isReader());
    QCOMPARE(m_f->service->currentUser().readerId, m_f->readerA);
    QVERIFY(!m_f->service->isAdmin());
}

void CoreTest::loginRejectsBadCredentials()
{
    const OperationResult wrongPw = m_f->service->login(QStringLiteral("S0001"), QStringLiteral("654321"));
    const OperationResult noUser  = m_f->service->login(QStringLiteral("S9999"), QStringLiteral("123456"));
    QVERIFY(!wrongPw.ok);
    QVERIFY(!noUser.ok);
    // 两种失败使用同一提示，不泄露账号是否存在
    QCOMPARE(wrongPw.message, noUser.message);
    QVERIFY(!m_f->service->login(QString(), QString()).ok);
    QVERIFY(!m_f->service->loggedIn());
}

void CoreTest::passwordStoredAsHash()
{
    QSqlQuery q(m_f->db->db());
    QVERIFY(q.exec(QStringLiteral("SELECT password_hash FROM users WHERE username='S0001'")) && q.next());
    const QString stored = q.value(0).toString();
    QVERIFY(!stored.contains(QStringLiteral("123456")));
    QVERIFY(stored.startsWith(QStringLiteral("pbkdf2-sha256$")));
    QVERIFY(UserRepository::verifyPassword(QStringLiteral("123456"), stored));
    QVERIFY(!UserRepository::verifyPassword(QStringLiteral("123457"), stored));
    // 随机盐：相同密码两次哈希结果不同
    QVERIFY(UserRepository::hashPassword(QStringLiteral("123456")) != UserRepository::hashPassword(QStringLiteral("123456")));
}

void CoreTest::readerCannotWrite()
{
    QVERIFY(m_f->service->borrowBook(m_f->bookA, m_f->readerB, 30).ok); // 管理员/内部调用先造一条在借记录
    const qint64 loanCount = count(*m_f->db, QStringLiteral("loans"));
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);

    Book nb; nb.isbn = QStringLiteral("9780000000777"); nb.title = QStringLiteral("越权新增"); nb.totalCopies = 1;
    Book edit; QVERIFY(m_f->service->findBookByIsbn(QStringLiteral("9780000000001"), &edit)); edit.title = QStringLiteral("被篡改");
    Reader nr; nr.readerNo = QStringLiteral("S7777"); nr.name = QStringLiteral("越权读者");

    // 读者可为自己借阅（见 readerSelfBorrow），因此这里的借阅尝试针对另一位读者
    const QVector<OperationResult> attempts = {
        m_f->service->addBook(nb),
        m_f->service->updateBook(edit),
        m_f->service->removeBook(m_f->bookC),
        m_f->service->addReader(nr),
        m_f->service->removeReader(m_f->readerB),
        m_f->service->borrowBook(m_f->bookA, m_f->readerB, 30), // 只能为自己借阅
        m_f->service->returnLoan(1),
        m_f->service->resetReaderPassword(m_f->readerB),
    };
    for (const OperationResult &r : attempts) {
        QVERIFY(!r.ok);
        QVERIFY(r.message.contains(QStringLiteral("权限不足")));
    }
    // 数据未被改动
    QCOMPARE(count(*m_f->db, QStringLiteral("books")), 3LL);
    QCOMPARE(count(*m_f->db, QStringLiteral("readers")), 3LL);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), loanCount);
    Book check; QVERIFY(m_f->service->findBookByIsbn(QStringLiteral("9780000000001"), &check));
    QCOMPARE(check.title, QStringLiteral("编译器构造"));
}

void CoreTest::readerSeesOnlyOwnData()
{
    QVERIFY(m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30).ok);
    QVERIFY(m_f->service->borrowBook(m_f->bookC, m_f->readerB, 30).ok);
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);

    QCOMPARE(m_f->service->readerLoans(m_f->readerA).size(), 1);          // 自己的
    QCOMPARE(m_f->service->readerLoans(m_f->readerB).size(), 0);          // 他人的
    QVERIFY(m_f->service->activeLoans().isEmpty());
    QVERIFY(m_f->service->overdueLoans().isEmpty());
    QVERIFY(m_f->service->recentLoans().isEmpty());
    QVERIFY(m_f->service->searchReaders(QString(), 0, 100).isEmpty());
    QCOMPARE(m_f->service->stats().totalBookTitles, 0LL);
    QVERIFY(m_f->service->categoryDistribution().isEmpty());

    Reader other;
    QVERIFY(!m_f->service->findReaderByNo(QStringLiteral("S0002"), &other));
    QVERIFY(!m_f->service->findReaderById(m_f->readerB, &other).ok);
    Reader self;
    QVERIFY(m_f->service->findReaderByNo(QStringLiteral("S0001"), &self));

    // 图书检索对读者开放
    BookFilter f; f.limit = 100;
    QCOMPARE(m_f->service->searchBooks(f).size(), 3);
}

void CoreTest::changePasswordRules()
{
    QVERIFY(!m_f->service->changePassword(QStringLiteral("123456"), QStringLiteral("abcdef")).ok); // 未登录
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);
    QVERIFY(!m_f->service->changePassword(QStringLiteral("000000"), QStringLiteral("abcdef")).ok); // 原密码错
    QVERIFY(!m_f->service->changePassword(QStringLiteral("123456"), QStringLiteral("123")).ok);    // 太短
    QVERIFY(!m_f->service->changePassword(QStringLiteral("123456"), QStringLiteral("123456")).ok); // 与原密码相同
    QVERIFY(m_f->service->changePassword(QStringLiteral("123456"), QStringLiteral("abcdef")).ok);

    m_f->service->logout();
    QVERIFY(!m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("abcdef")).ok);
}

void CoreTest::adminResetsReaderPassword()
{
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);
    QVERIFY(m_f->service->changePassword(QStringLiteral("123456"), QStringLiteral("abcdef")).ok);
    m_f->service->logout();

    QVERIFY(m_f->service->login(UserRepository::defaultAdminUsername(), UserRepository::defaultAdminPassword()).ok);
    OperationResult r = m_f->service->resetReaderPassword(m_f->readerA);
    QVERIFY2(r.ok, qPrintable(r.message));
    m_f->service->logout();

    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);
}

void CoreTest::accountFollowsReaderLifecycle()
{
    // 读者证号变更 → 登录名同步变更
    Reader r; QVERIFY(m_f->service->findReaderByNo(QStringLiteral("S0002"), &r));
    r.readerNo = QStringLiteral("S0002X");
    QVERIFY(m_f->service->updateReader(r).ok);
    QVERIFY(!m_f->service->login(QStringLiteral("S0002"), QStringLiteral("123456")).ok);
    QVERIFY(m_f->service->login(QStringLiteral("S0002X"), QStringLiteral("123456")).ok);
    m_f->service->logout();

    // 删除读者 → 账号级联删除
    QVERIFY(m_f->service->removeReader(m_f->readerB).ok);
    QSqlQuery q(m_f->db->db());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM users WHERE reader_id IS NOT NULL")) && q.next());
    QCOMPARE(q.value(0).toInt(), 2); // 仅剩读者甲与冻结读者
    QVERIFY(!m_f->service->login(QStringLiteral("S0002X"), QStringLiteral("123456")).ok);

    // 读者证号重复时，读者与账号都不会残留
    Reader dup; dup.readerNo = QStringLiteral("S0001"); dup.name = QStringLiteral("重复");
    QVERIFY(!m_f->service->addReader(dup).ok);
    QCOMPARE(count(*m_f->db, QStringLiteral("readers")), 2LL);
}

void CoreTest::legacyReaderGetsAccountOnLogin()
{
    // 模拟账号体系上线前直接写入 readers 表的读者（如 lib-datagen 生成的数据）
    QSqlQuery q(m_f->db->db());
    QVERIFY(q.exec(QStringLiteral(
        "INSERT INTO readers(reader_no,name,type,department,status,created_at) "
        "VALUES('L0001','历史读者','学生','','ACTIVE','2026-01-01 00:00:00')")));
    OperationResult r = m_f->service->login(QStringLiteral("L0001"), QStringLiteral("123456"));
    QVERIFY2(r.ok, qPrintable(r.message));
    QVERIFY(m_f->service->currentUser().isReader());
}

// ---------------------------------------------------------------------------
// 预约与自助借阅
// ---------------------------------------------------------------------------
namespace {
QString reservationStatus(Database &db, qint64 id)
{
    QSqlQuery q(db.db());
    q.prepare(QStringLiteral("SELECT status FROM reservations WHERE id = ?"));
    q.addBindValue(id);
    return (q.exec() && q.next()) ? q.value(0).toString() : QString();
}
} // namespace

void CoreTest::readerSelfBorrow()
{
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);

    OperationResult r = m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30);
    QVERIFY2(r.ok, qPrintable(r.message));
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), 2);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 1LL);

    // 不能替他人借阅，也不能归还（归还仍由管理员办理）
    QVERIFY(!m_f->service->borrowBook(m_f->bookA, m_f->readerB, 30).ok);
    QVERIFY(!m_f->service->returnLoan(r.id).ok);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 1LL);
}

void CoreTest::reservationLifecycle()
{
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);

    OperationResult r = m_f->service->reserveBook(m_f->bookA, m_f->readerA);
    QVERIFY2(r.ok, qPrintable(r.message));
    // 重复预约、替他人预约均被拒绝
    QVERIFY(!m_f->service->reserveBook(m_f->bookA, m_f->readerA).ok);
    QVERIFY(!m_f->service->reserveBook(m_f->bookC, m_f->readerB).ok);
    // 预约不锁库存
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), 3);
    // 读者只能看到自己的预约；管理员接口对读者不可见
    QCOMPARE(m_f->service->readerReservations(m_f->readerA).size(), 1);
    QCOMPARE(m_f->service->readerReservations(m_f->readerB).size(), 0);
    QVERIFY(m_f->service->reservations().isEmpty());

    // 管理员确认 → 走标准借阅事务，预约变为 FULFILLED
    m_f->service->logout();
    QVERIFY(m_f->service->login(UserRepository::defaultAdminUsername(), UserRepository::defaultAdminPassword()).ok);
    QCOMPARE(m_f->service->reservations().size(), 1);
    OperationResult f = m_f->service->fulfillReservation(r.id);
    QVERIFY2(f.ok, qPrintable(f.message));
    QCOMPARE(stockOf(*m_f->db, m_f->bookA), 2);
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 1LL);
    QCOMPARE(reservationStatus(*m_f->db, r.id), Reservation::statusFulfilled());
    // 已处理的预约不能再次确认
    QVERIFY(!m_f->service->fulfillReservation(r.id).ok);
}

void CoreTest::reservationRules()
{
    // 冻结读者不能预约
    QVERIFY(!m_f->service->reserveBook(m_f->bookA, m_f->readerFrozen).ok);

    // 已借未还的书不能再预约
    QVERIFY(m_f->service->borrowBook(m_f->bookA, m_f->readerA, 30).ok);
    QVERIFY(!m_f->service->reserveBook(m_f->bookA, m_f->readerA).ok);

    // 有未处理预约的图书 / 读者不能删除
    QVERIFY(m_f->service->reserveBook(m_f->bookC, m_f->readerA).ok);
    QVERIFY(!m_f->service->removeBook(m_f->bookC).ok);
    QVERIFY(!m_f->service->removeReader(m_f->readerA).ok);

    // 读者自助借阅会消掉自己对该书的预约
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);
    QVERIFY(m_f->service->borrowBook(m_f->bookC, m_f->readerA, 30).ok);
    QSqlQuery q(m_f->db->db());
    q.prepare(QStringLiteral("SELECT status FROM reservations WHERE book_id = ? AND reader_id = ?"));
    q.addBindValue(m_f->bookC);
    q.addBindValue(m_f->readerA);
    QVERIFY(q.exec() && q.next());
    QCOMPARE(q.value(0).toString(), Reservation::statusFulfilled());

    // 库存不足时确认失败，预约保持等待
    m_f->service->logout();
    OperationResult wait = m_f->service->reserveBook(m_f->bookB, m_f->readerB); // 图书 B 为 0 册
    QVERIFY2(wait.ok, qPrintable(wait.message));
    OperationResult f = m_f->service->fulfillReservation(wait.id);
    QVERIFY(!f.ok);
    QVERIFY(f.message.contains(QStringLiteral("库存不足")));
    QCOMPARE(reservationStatus(*m_f->db, wait.id), Reservation::statusActive());
    QCOMPARE(count(*m_f->db, QStringLiteral("loans")), 2LL);
}

void CoreTest::reservationExpiryAndCancel()
{
    OperationResult mine = m_f->service->reserveBook(m_f->bookA, m_f->readerA);
    OperationResult other = m_f->service->reserveBook(m_f->bookC, m_f->readerB);
    QVERIFY(mine.ok && other.ok);

    // 读者不能取消他人的预约
    QVERIFY(m_f->service->login(QStringLiteral("S0001"), QStringLiteral("123456")).ok);
    QVERIFY(!m_f->service->cancelReservation(other.id).ok);
    // 可以取消自己的预约，但只能取消一次
    QVERIFY(m_f->service->cancelReservation(mine.id).ok);
    QCOMPARE(reservationStatus(*m_f->db, mine.id), Reservation::statusCancelled());
    QVERIFY(!m_f->service->cancelReservation(mine.id).ok);

    // 过期：把有效期改到过去（同时回拨预约时间以满足 CHECK 约束）
    QSqlQuery q(m_f->db->db());
    q.prepare(QStringLiteral("UPDATE reservations SET created_at='1999-12-29 00:00:00', "
                            "expires_at='2000-01-01 00:00:00' WHERE id = ?"));
    q.addBindValue(other.id);
    QVERIFY(q.exec());
    m_f->service->logout();
    QVERIFY(m_f->service->login(UserRepository::defaultAdminUsername(), UserRepository::defaultAdminPassword()).ok);
    const QVector<Reservation> all = m_f->service->reservations();
    QCOMPARE(all.size(), 2);
    for (const Reservation &v : all) {
        if (v.id == other.id)
            QCOMPARE(v.status, Reservation::statusExpired());
    }
    // 过期的预约既不能确认也不能取消
    QVERIFY(!m_f->service->fulfillReservation(other.id).ok);
    QVERIFY(!m_f->service->cancelReservation(other.id).ok);
    // 管理员可取消任何未处理的预约
    OperationResult third = m_f->service->reserveBook(m_f->bookA, m_f->readerB);
    QVERIFY(third.ok);
    QVERIFY(m_f->service->cancelReservation(third.id).ok);
}

QTEST_MAIN(CoreTest)
#include "test_core.moc"
