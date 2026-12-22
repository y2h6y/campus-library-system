#include "library/LibraryService.h"

#include <QDateTime>
#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lib {

namespace {
const QString kTimeFormat = QStringLiteral("yyyy-MM-dd HH:mm:ss");
QString nowString() { return QDateTime::currentDateTime().toString(kTimeFormat); }
} // namespace

LibraryService::LibraryService(Database &db)
    : m_db(db)
    , m_books(db.db())
    , m_readers(db.db())
    , m_loans(db.db())
    , m_stats(db.db())
    , m_reservations(db.db())
    , m_users(db.db())
{
    QString error;
    if (!m_users.ensureDefaultAdmin(&error))
        qWarning("创建内置管理员失败：%s", qPrintable(error));
}

// ---------------------------------------------------------------------------
// 账号与权限
// ---------------------------------------------------------------------------
namespace {
const QString kDenied = QStringLiteral("权限不足：该操作仅管理员可执行");
}

OperationResult LibraryService::requireAdmin() const
{
    return isAdmin() ? OperationResult::success() : OperationResult::failure(kDenied);
}

bool LibraryService::canAccessReader(qint64 readerId) const
{
    return isAdmin() || (m_user && m_user->readerId == readerId);
}

const User &LibraryService::currentUser() const
{
    static const User internal{0, QStringLiteral("system"), User::roleAdmin(), 0,
                               QStringLiteral("系统（内部调用）")};
    return m_user ? *m_user : internal;
}

OperationResult LibraryService::login(const QString &username, const QString &password)
{
    const QString name = username.trimmed();
    if (name.isEmpty() || password.isEmpty())
        return OperationResult::failure(QStringLiteral("请输入账号和密码"));

    User user;
    QString stored;
    if (!m_users.findByUsername(name, &user, &stored)) {
        // 账号体系上线之前登记的读者没有账号：首次登录时按默认规则补建，再正常校验密码
        Reader legacy;
        if (m_readers.findByNo(name, &legacy)
            && m_users.createReaderAccount(legacy.id, legacy.readerNo).ok)
            m_users.findByUsername(name, &user, &stored);
    }
    // 账号不存在与密码错误使用同一提示，避免泄露账号是否存在
    if (user.id == 0 || !UserRepository::verifyPassword(password, stored))
        return OperationResult::failure(QStringLiteral("账号或密码错误"));

    m_user = user;
    return OperationResult::success(
        QStringLiteral("登录成功：%1（%2）")
            .arg(user.displayName, user.isAdmin() ? QStringLiteral("管理员") : QStringLiteral("读者")),
        user.id);
}

OperationResult LibraryService::changePassword(const QString &oldPassword, const QString &newPassword)
{
    if (!m_user)
        return OperationResult::failure(QStringLiteral("请先登录"));
    if (newPassword.size() < UserRepository::minPasswordLength())
        return OperationResult::failure(
            QStringLiteral("新密码至少 %1 位").arg(UserRepository::minPasswordLength()));
    if (newPassword == oldPassword)
        return OperationResult::failure(QStringLiteral("新密码不能与原密码相同"));

    User current;
    QString stored;
    if (!m_users.findByUsername(m_user->username, &current, &stored)
        || !UserRepository::verifyPassword(oldPassword, stored))
        return OperationResult::failure(QStringLiteral("原密码不正确"));

    OperationResult r = m_users.setPassword(current.id, newPassword);
    return r.ok ? OperationResult::success(QStringLiteral("密码已修改"), current.id) : r;
}

OperationResult LibraryService::resetReaderPassword(qint64 readerId)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    Reader reader;
    if (!m_readers.findById(readerId, &reader).ok)
        return OperationResult::failure(QStringLiteral("读者不存在"));

    User account;
    OperationResult r = m_users.findByReaderId(readerId, &account)
        ? m_users.setPassword(account.id, UserRepository::defaultReaderPassword())
        : m_users.createReaderAccount(readerId, reader.readerNo);
    if (!r.ok)
        return OperationResult::failure(QStringLiteral("重置密码失败：%1").arg(r.message));
    return OperationResult::success(
        QStringLiteral("已将 %1 的密码重置为初始密码 %2")
            .arg(reader.name, UserRepository::defaultReaderPassword()),
        readerId);
}

// ---------------------------------------------------------------------------
// 图书
// ---------------------------------------------------------------------------
OperationResult LibraryService::addBook(Book &book)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    if (book.availableCopies == 0 && book.totalCopies > 0)
        book.availableCopies = book.totalCopies; // 新入库默认全部可借
    if (book.totalCopies < 0)
        return OperationResult::failure(QStringLiteral("总册数不能为负数"));

    OperationResult result = m_books.insert(book);
    if (result.ok)
        book.id = result.id; // 回填主键，便于调用方继续引用
    return result;
}

OperationResult LibraryService::updateBook(const Book &book)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    return m_books.update(book);
}

OperationResult LibraryService::removeBook(qint64 id)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    if (m_reservations.activeCountOfBook(id) > 0)
        return OperationResult::failure(QStringLiteral("该图书仍有未处理的预约，不允许删除"));
    return m_books.remove(id);
}

QVector<Book> LibraryService::searchBooks(const BookFilter &filter, qint64 *totalCount) const
{
    return m_books.search(filter, totalCount);
}

OperationResult LibraryService::findBookById(qint64 id, Book *out) const
{
    return m_books.findById(id, out);
}

bool LibraryService::findBookByIsbn(const QString &isbn, Book *out) const
{
    return m_books.findByIsbn(isbn, out);
}

// ---------------------------------------------------------------------------
// 读者
// ---------------------------------------------------------------------------
OperationResult LibraryService::addReader(Reader &reader)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;

    // 登记读者与创建登录账号必须同时成功：读者证号即登录名，初始密码为默认密码
    QSqlDatabase &db = m_db.db();
    if (!db.transaction())
        return OperationResult::failure(QStringLiteral("开启事务失败：%1").arg(db.lastError().text()));

    OperationResult result = m_readers.insert(reader);
    if (!result.ok) {
        db.rollback();
        return result;
    }
    const OperationResult account = m_users.createReaderAccount(result.id, reader.readerNo);
    if (!account.ok) {
        db.rollback();
        return OperationResult::failure(QStringLiteral("创建读者登录账号失败：%1").arg(account.message));
    }
    if (!db.commit()) {
        const QString msg = db.lastError().text();
        db.rollback();
        return OperationResult::failure(QStringLiteral("提交失败：%1").arg(msg));
    }

    reader.id = result.id;
    result.message = QStringLiteral("读者 %1 已登记，登录账号为读者证号，初始密码 %2")
                         .arg(reader.name, UserRepository::defaultReaderPassword());
    return result;
}

OperationResult LibraryService::updateReader(const Reader &reader)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;

    // 读者证号就是登录名，修改证号时登录名同步变更
    QSqlDatabase &db = m_db.db();
    if (!db.transaction())
        return OperationResult::failure(QStringLiteral("开启事务失败：%1").arg(db.lastError().text()));
    OperationResult result = m_readers.update(reader);
    if (!result.ok) {
        db.rollback();
        return result;
    }
    const OperationResult renamed = m_users.renameForReader(reader.id, reader.readerNo);
    if (!renamed.ok) {
        db.rollback();
        return OperationResult::failure(QStringLiteral("同步登录名失败：%1").arg(renamed.message));
    }
    if (!db.commit()) {
        const QString msg = db.lastError().text();
        db.rollback();
        return OperationResult::failure(QStringLiteral("提交失败：%1").arg(msg));
    }
    return result;
}

OperationResult LibraryService::removeReader(qint64 id)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    if (m_reservations.activeCountOfReader(id) > 0)
        return OperationResult::failure(QStringLiteral("该读者仍有未处理的预约，不允许删除"));
    return m_readers.remove(id);
}

QVector<Reader> LibraryService::searchReaders(const QString &keyword, int offset, int limit,
                                              qint64 *totalCount) const
{
    if (!isAdmin()) {
        if (totalCount)
            *totalCount = 0;
        return {};
    }
    return m_readers.search(keyword, offset, limit, totalCount);
}

OperationResult LibraryService::findReaderById(qint64 id, Reader *out) const
{
    if (!canAccessReader(id))
        return OperationResult::failure(kDenied);
    return m_readers.findById(id, out);
}

bool LibraryService::findReaderByNo(const QString &readerNo, Reader *out) const
{
    Reader found;
    if (!m_readers.findByNo(readerNo, &found) || !canAccessReader(found.id))
        return false;
    if (out)
        *out = found;
    return true;
}

// ---------------------------------------------------------------------------
// 借阅：校验读者与库存 → 开启事务 → 条件扣减库存 → 新增借阅记录 → 提交/回滚
// ---------------------------------------------------------------------------
OperationResult LibraryService::borrowBook(qint64 bookId, qint64 readerId, int loanDays)
{
    // 管理员可为任何读者借阅；读者只能为自己借阅
    if (!canAccessReader(readerId))
        return OperationResult::failure(kDenied);
    return borrowInTransaction(bookId, readerId, loanDays);
}

OperationResult LibraryService::borrowInTransaction(qint64 bookId, qint64 readerId, int loanDays)
{
    if (bookId <= 0 || readerId <= 0)
        return OperationResult::failure(QStringLiteral("请先选择读者与图书"));
    if (loanDays <= 0 || loanDays > 365)
        return OperationResult::failure(QStringLiteral("借期须在 1~365 天之间"));

    QSqlDatabase &db = m_db.db();
    if (!db.transaction())
        return OperationResult::failure(QStringLiteral("开启事务失败：%1").arg(db.lastError().text()));

    auto rollback = [&db](const QString &msg) {
        db.rollback();
        return OperationResult::failure(msg);
    };

    // —— 以下校验全部在事务内重新执行，避免校验与写入之间状态被改变 ——
    Reader reader;
    if (!m_readers.findById(readerId, &reader).ok)
        return rollback(QStringLiteral("读者不存在"));
    if (!reader.active())
        return rollback(QStringLiteral("读者状态为冻结，禁止借阅"));

    Book book;
    if (!m_books.findById(bookId, &book).ok)
        return rollback(QStringLiteral("图书不存在"));
    if (book.availableCopies <= 0)
        return rollback(QStringLiteral("库存不足：该图书当前无可借册数"));
    if (m_loans.hasActiveLoan(readerId, bookId))
        return rollback(QStringLiteral("该读者已借阅此书且尚未归还，拒绝重复提交"));

    QString err;
    if (!m_loans.decrementStock(bookId, &err))
        return rollback(err.isEmpty() ? QStringLiteral("扣减库存失败") : err);

    // 故障注入：库存已扣减、借阅记录尚未写入时触发一次真实的外键错误
    if (m_fault == FaultPoint::AfterStockUpdate) {
        if (!injectForeignKeyFailure(&err))
            return rollback(QStringLiteral("故障注入（库存更新后）触发：%1").arg(err));
        return rollback(QStringLiteral("故障注入未按预期失败"));
    }

    const QDateTime now = QDateTime::currentDateTime();
    qint64 newId = 0;
    if (!m_loans.insertLoan(bookId, readerId,
                            now.toString(kTimeFormat),
                            now.addDays(loanDays).toString(kTimeFormat),
                            &newId, &err)) {
        return rollback(err);
    }

    // 借阅成功即视为该读者对此书的预约已兑现（自助借阅与管理员确认预约走同一条路径）
    if (!m_reservations.fulfillActive(readerId, bookId, &err))
        return rollback(QStringLiteral("更新预约状态失败：%1").arg(err));

    // 故障注入：记录已写入、提交之前触发一次真实的 CHECK 约束错误
    if (m_fault == FaultPoint::BeforeCommit) {
        if (!injectCheckFailure(newId, &err))
            return rollback(QStringLiteral("故障注入（提交前）触发：%1").arg(err));
        return rollback(QStringLiteral("故障注入未按预期失败"));
    }

    if (!db.commit()) {
        const QString msg = db.lastError().text();
        db.rollback();
        return OperationResult::failure(QStringLiteral("提交失败：%1").arg(msg));
    }

    return OperationResult::success(
        QStringLiteral("借阅成功：《%1》，应还日期 %2")
            .arg(book.title, now.addDays(loanDays).toString(QStringLiteral("yyyy-MM-dd"))),
        newId);
}

// ---------------------------------------------------------------------------
// 预约：读者提交请求 → 管理员确认后转为借阅；不锁库存，不影响可借册数
// ---------------------------------------------------------------------------
OperationResult LibraryService::reserveBook(qint64 bookId, qint64 readerId)
{
    if (!canAccessReader(readerId))
        return OperationResult::failure(kDenied);
    if (bookId <= 0 || readerId <= 0)
        return OperationResult::failure(QStringLiteral("请先选择读者与图书"));

    Reader reader;
    if (!m_readers.findById(readerId, &reader).ok)
        return OperationResult::failure(QStringLiteral("读者不存在"));
    if (!reader.active())
        return OperationResult::failure(QStringLiteral("读者状态为冻结，禁止预约"));

    Book book;
    if (!m_books.findById(bookId, &book).ok)
        return OperationResult::failure(QStringLiteral("图书不存在"));
    if (m_loans.hasActiveLoan(readerId, bookId))
        return OperationResult::failure(QStringLiteral("您已借阅此书且尚未归还，无需预约"));
    if (m_reservations.hasActive(readerId, bookId))
        return OperationResult::failure(QStringLiteral("您已预约过这本书"));

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime expires = now.addDays(reservationHoldDays());
    OperationResult r = m_reservations.insert(bookId, readerId,
                                              now.toString(kTimeFormat),
                                              expires.toString(kTimeFormat));
    if (!r.ok)
        return OperationResult::failure(QStringLiteral("预约失败：%1").arg(r.message));
    return OperationResult::success(
        QStringLiteral("预约成功：《%1》，请在 %2 前到馆办理借阅")
            .arg(book.title, expires.toString(QStringLiteral("yyyy-MM-dd"))),
        r.id);
}

OperationResult LibraryService::cancelReservation(qint64 reservationId)
{
    if (reservationId <= 0)
        return OperationResult::failure(QStringLiteral("请先选择要取消的预约"));

    Reservation v;
    if (!m_reservations.findById(reservationId, &v).ok)
        return OperationResult::failure(QStringLiteral("预约记录不存在"));
    if (!canAccessReader(v.readerId))
        return OperationResult::failure(kDenied);

    m_reservations.expireOverdue(nowString());
    QString err;
    const int affected = m_reservations.cancel(reservationId, &err);
    if (affected < 0)
        return OperationResult::failure(QStringLiteral("取消预约失败：%1").arg(err));
    if (affected == 0)
        return OperationResult::failure(QStringLiteral("该预约已处理或已过期，无法取消"));
    return OperationResult::success(QStringLiteral("预约已取消：《%1》").arg(v.bookTitle), reservationId);
}

OperationResult LibraryService::fulfillReservation(qint64 reservationId)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    if (reservationId <= 0)
        return OperationResult::failure(QStringLiteral("请先选择要确认的预约"));

    m_reservations.expireOverdue(nowString());
    Reservation v;
    if (!m_reservations.findById(reservationId, &v).ok)
        return OperationResult::failure(QStringLiteral("预约记录不存在"));
    if (!v.active())
        return OperationResult::failure(QStringLiteral("该预约已处理或已过期，无法确认"));

    // 确认即走标准借阅事务：读者状态、库存、重复借阅都会再校验一次；
    // 成功后同一事务内把预约置为 FULFILLED。库存不足时借阅失败，预约保持等待。
    OperationResult r = borrowInTransaction(v.bookId, v.readerId, 30);
    if (!r.ok)
        return OperationResult::failure(QStringLiteral("确认失败（预约继续等待）：%1").arg(r.message));
    return OperationResult::success(
        QStringLiteral("已确认预约并借出：《%1》，借阅人 %2").arg(v.bookTitle, v.readerName),
        reservationId);
}

QVector<Reservation> LibraryService::reservations(int limit) const
{
    if (!isAdmin())
        return {};
    m_reservations.expireOverdue(nowString()); // 列表前先把已过期的置为 EXPIRED
    return m_reservations.list(limit);
}

QVector<Reservation> LibraryService::readerReservations(qint64 readerId, int limit) const
{
    if (!canAccessReader(readerId))
        return {};
    m_reservations.expireOverdue(nowString());
    return m_reservations.listOfReader(readerId, limit);
}

// ---------------------------------------------------------------------------
// 归还：核验未归还记录 → 更新归还状态 → 恢复库存 → 提交/回滚
// ---------------------------------------------------------------------------
OperationResult LibraryService::returnLoan(qint64 loanId)
{
    if (auto d = requireAdmin(); !d.ok)
        return d;
    if (loanId <= 0)
        return OperationResult::failure(QStringLiteral("请先选择要归还的借阅记录"));

    QSqlDatabase &db = m_db.db();
    if (!db.transaction())
        return OperationResult::failure(QStringLiteral("开启事务失败：%1").arg(db.lastError().text()));

    auto rollback = [&db](const QString &msg) {
        db.rollback();
        return OperationResult::failure(msg);
    };

    Loan loan;
    if (!m_loans.findById(loanId, &loan).ok)
        return rollback(QStringLiteral("借阅记录不存在"));
    if (!loan.active())
        return rollback(QStringLiteral("该记录已归还，拒绝重复归还"));

    QString err;
    // 条件更新：仅当归还前状态为 BORROWED 时才生效，重复归还影响行数为 0
    const int affected = m_loans.markReturned(loanId, nowString(), &err);
    if (affected != 1)
        return rollback(err.isEmpty() ? QStringLiteral("该记录已归还，拒绝重复归还") : err);

    // 故障注入：归还状态已更新、库存尚未恢复时触发一次真实的外键错误
    if (m_fault == FaultPoint::AfterReturnMarked) {
        if (!injectForeignKeyFailure(&err))
            return rollback(QStringLiteral("故障注入（归还后、恢复库存前）触发：%1").arg(err));
        return rollback(QStringLiteral("故障注入未按预期失败"));
    }

    if (!m_loans.incrementStock(loan.bookId, &err))
        return rollback(QStringLiteral("恢复库存失败：%1").arg(err));

    if (!db.commit()) {
        const QString msg = db.lastError().text();
        db.rollback();
        return OperationResult::failure(QStringLiteral("提交失败：%1").arg(msg));
    }

    return OperationResult::success(
        QStringLiteral("归还成功：《%1》，借阅人 %2").arg(loan.bookTitle, loan.readerName),
        loanId);
}

// ---------------------------------------------------------------------------
// 查询与统计
// ---------------------------------------------------------------------------
QVector<Loan> LibraryService::activeLoans(int limit) const { return isAdmin() ? m_loans.activeLoans(limit) : QVector<Loan>(); }
QVector<Loan> LibraryService::readerLoans(qint64 readerId, int limit) const { return canAccessReader(readerId) ? m_loans.loansOfReader(readerId, limit) : QVector<Loan>(); }
QVector<Loan> LibraryService::recentLoans(int limit) const { return isAdmin() ? m_loans.recentLoans(limit) : QVector<Loan>(); }

QVector<Loan> LibraryService::overdueLoans(int limit) const
{
    if (!isAdmin())
        return {};
    return m_loans.overdueLoans(nowString(), limit);
}

StatsSnapshot LibraryService::stats() const { return isAdmin() ? m_stats.snapshot(nowString()) : StatsSnapshot{}; }

QVector<QPair<QString, qint64>> LibraryService::categoryDistribution(int limit) const
{
    if (!isAdmin())
        return {};
    return m_stats.categoryDistribution(limit);
}

QVector<QPair<QString, qint64>> LibraryService::topBorrowedBooks(int limit) const
{
    if (!isAdmin())
        return {};
    return m_stats.topBorrowedBooks(limit);
}

// ---------------------------------------------------------------------------
// 故障注入实现：都是真实的数据库错误，而非“直接 return false”
// ---------------------------------------------------------------------------
bool LibraryService::injectForeignKeyFailure(QString *error)
{
    QSqlQuery q(m_db.db());
    q.prepare(QStringLiteral(
        "INSERT INTO loans(book_id,reader_id,borrow_at,due_at,return_at,status) "
        "VALUES(?,?,?,?,NULL,'BORROWED')"));
    q.addBindValue(1);            // 存在的图书
    q.addBindValue(999999999);    // 不存在的读者 → 违反外键约束
    q.addBindValue(nowString());
    q.addBindValue(nowString());
    if (q.exec())
        return true; // 意外成功，交给调用方判定
    if (error)
        *error = q.lastError().text();
    return false;
}

bool LibraryService::injectCheckFailure(qint64 loanId, QString *error)
{
    QSqlQuery q(m_db.db());
    q.prepare(QStringLiteral(
        "UPDATE loans SET due_at = '1970-01-01 00:00:00' WHERE id = ?"));
    q.addBindValue(loanId);
    if (q.exec())
        return true; // 意外成功
    if (error)
        *error = q.lastError().text();
    return false;
}

} // namespace lib
