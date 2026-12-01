#include "library/LibraryService.h"

#include <QDateTime>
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
{
}

// ---------------------------------------------------------------------------
// 图书
// ---------------------------------------------------------------------------
OperationResult LibraryService::addBook(Book &book)
{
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
    return m_books.update(book);
}

OperationResult LibraryService::removeBook(qint64 id)
{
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
    OperationResult result = m_readers.insert(reader);
    if (result.ok)
        reader.id = result.id;
    return result;
}

OperationResult LibraryService::updateReader(const Reader &reader)
{
    return m_readers.update(reader);
}

OperationResult LibraryService::removeReader(qint64 id)
{
    return m_readers.remove(id);
}

QVector<Reader> LibraryService::searchReaders(const QString &keyword, int offset, int limit,
                                              qint64 *totalCount) const
{
    return m_readers.search(keyword, offset, limit, totalCount);
}

OperationResult LibraryService::findReaderById(qint64 id, Reader *out) const
{
    return m_readers.findById(id, out);
}

bool LibraryService::findReaderByNo(const QString &readerNo, Reader *out) const
{
    return m_readers.findByNo(readerNo, out);
}

// ---------------------------------------------------------------------------
// 借阅：校验读者与库存 → 开启事务 → 条件扣减库存 → 新增借阅记录 → 提交/回滚
// ---------------------------------------------------------------------------
OperationResult LibraryService::borrowBook(qint64 bookId, qint64 readerId, int loanDays)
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
// 归还：核验未归还记录 → 更新归还状态 → 恢复库存 → 提交/回滚
// ---------------------------------------------------------------------------
OperationResult LibraryService::returnLoan(qint64 loanId)
{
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
QVector<Loan> LibraryService::activeLoans(int limit) const { return m_loans.activeLoans(limit); }
QVector<Loan> LibraryService::readerLoans(qint64 readerId, int limit) const { return m_loans.loansOfReader(readerId, limit); }
QVector<Loan> LibraryService::recentLoans(int limit) const { return m_loans.recentLoans(limit); }

QVector<Loan> LibraryService::overdueLoans(int limit) const
{
    return m_loans.overdueLoans(nowString(), limit);
}

StatsSnapshot LibraryService::stats() const { return m_stats.snapshot(nowString()); }

QVector<QPair<QString, qint64>> LibraryService::categoryDistribution(int limit) const
{
    return m_stats.categoryDistribution(limit);
}

QVector<QPair<QString, qint64>> LibraryService::topBorrowedBooks(int limit) const
{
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
