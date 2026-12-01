#include "library/LoanRepository.h"

#include <QSqlError>
#include <QVariant>

namespace lib {

namespace {

const char *kLoanSelect =
    "SELECT l.id, l.book_id, l.reader_id, l.borrow_at, l.due_at, l.return_at, l.status, "
    "       b.title, b.isbn, r.name, r.reader_no "
    "FROM loans l "
    "JOIN books b   ON b.id = l.book_id "
    "JOIN readers r ON r.id = l.reader_id ";

} // namespace

LoanRepository::LoanRepository(QSqlDatabase &db) : m_db(db) {}

Loan LoanRepository::fromQuery(const QSqlQuery &q)
{
    Loan l;
    l.id         = q.value(0).toLongLong();
    l.bookId     = q.value(1).toLongLong();
    l.readerId   = q.value(2).toLongLong();
    l.borrowAt   = q.value(3).toString();
    l.dueAt      = q.value(4).toString();
    l.returnAt   = q.value(5).toString();
    l.status     = q.value(6).toString();
    l.bookTitle  = q.value(7).toString();
    l.isbn       = q.value(8).toString();
    l.readerName = q.value(9).toString();
    l.readerNo   = q.value(10).toString();
    return l;
}

QVector<Loan> LoanRepository::activeLoans(int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kLoanSelect)
              + QStringLiteral("WHERE l.return_at IS NULL ORDER BY l.due_at LIMIT ?"));
    q.addBindValue(limit);
    QVector<Loan> out;
    if (q.exec()) {
        while (q.next())
            out.append(fromQuery(q));
    }
    return out;
}

QVector<Loan> LoanRepository::loansOfReader(qint64 readerId, int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kLoanSelect)
              + QStringLiteral("WHERE l.reader_id = ? ORDER BY l.borrow_at DESC LIMIT ?"));
    q.addBindValue(readerId);
    q.addBindValue(limit);
    QVector<Loan> out;
    if (q.exec()) {
        while (q.next())
            out.append(fromQuery(q));
    }
    return out;
}

QVector<Loan> LoanRepository::overdueLoans(const QString &asOf, int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kLoanSelect)
              + QStringLiteral("WHERE l.return_at IS NULL AND l.due_at < ? ORDER BY l.due_at LIMIT ?"));
    q.addBindValue(asOf);
    q.addBindValue(limit);
    QVector<Loan> out;
    if (q.exec()) {
        while (q.next())
            out.append(fromQuery(q));
    }
    return out;
}

QVector<Loan> LoanRepository::recentLoans(int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kLoanSelect)
              + QStringLiteral("ORDER BY l.borrow_at DESC, l.id DESC LIMIT ?"));
    q.addBindValue(limit);
    QVector<Loan> out;
    if (q.exec()) {
        while (q.next())
            out.append(fromQuery(q));
    }
    return out;
}

OperationResult LoanRepository::findById(qint64 id, Loan *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kLoanSelect) + QStringLiteral("WHERE l.id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return OperationResult::failure(q.lastError().text());
    if (!q.next())
        return OperationResult::failure(QStringLiteral("借阅记录不存在"));
    if (out)
        *out = fromQuery(q);
    return OperationResult::success(QString(), id);
}

bool LoanRepository::hasActiveLoan(qint64 readerId, qint64 bookId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM loans WHERE reader_id = ? AND book_id = ? AND return_at IS NULL LIMIT 1"));
    q.addBindValue(readerId);
    q.addBindValue(bookId);
    return q.exec() && q.next();
}

qint64 LoanRepository::activeLoanCount() const
{
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM loans WHERE return_at IS NULL")) && q.next())
        return q.value(0).toLongLong();
    return 0;
}

qint64 LoanRepository::activeLoanCountOfBook(qint64 bookId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM loans WHERE book_id = ? AND return_at IS NULL"));
    q.addBindValue(bookId);
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return 0;
}

bool LoanRepository::decrementStock(qint64 bookId, QString *error)
{
    // 条件更新：把“检查库存”和“扣减库存”合并为一条原子语句，
    // 避免“先查后改”之间的竞态；并发写入时由 SQLite 的写锁串行化。
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE books SET available_copies = available_copies - 1 "
        "WHERE id = ? AND available_copies > 0"));
    q.addBindValue(bookId);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    if (q.numRowsAffected() != 1) {
        if (error)
            *error = QStringLiteral("库存不足：该图书当前无可借册数");
        return false;
    }
    return true;
}

bool LoanRepository::incrementStock(qint64 bookId, QString *error)
{
    // 上限保护：可借册数不得超过总册数，用于防御重复归还导致的重复增加。
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE books SET available_copies = available_copies + 1 "
        "WHERE id = ? AND available_copies < total_copies"));
    q.addBindValue(bookId);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    if (q.numRowsAffected() != 1) {
        if (error)
            *error = QStringLiteral("库存已满或图书不存在，拒绝重复恢复");
        return false;
    }
    return true;
}

bool LoanRepository::insertLoan(qint64 bookId, qint64 readerId,
                                const QString &borrowAt, const QString &dueAt,
                                qint64 *newId, QString *error)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO loans(book_id,reader_id,borrow_at,due_at,return_at,status) "
        "VALUES(?,?,?,?,NULL,'BORROWED')"));
    q.addBindValue(bookId);
    q.addBindValue(readerId);
    q.addBindValue(borrowAt);
    q.addBindValue(dueAt);
    if (!q.exec()) {
        if (error) {
            const QString text = q.lastError().text();
            *error = text.contains(QStringLiteral("UNIQUE constraint failed"))
                         ? QStringLiteral("该读者已借阅此书且尚未归还，拒绝重复提交")
                         : QStringLiteral("写入借阅记录失败：%1").arg(text);
        }
        return false;
    }
    if (newId)
        *newId = q.lastInsertId().toLongLong();
    return true;
}

int LoanRepository::markReturned(qint64 loanId, const QString &returnAt, QString *error)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE loans SET return_at = ?, status = 'RETURNED' "
        "WHERE id = ? AND return_at IS NULL AND status = 'BORROWED'"));
    q.addBindValue(returnAt);
    q.addBindValue(loanId);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return 0;
    }
    return q.numRowsAffected();
}

} // namespace lib
