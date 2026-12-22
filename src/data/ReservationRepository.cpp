#include "library/ReservationRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lib {

namespace {

const char *kSelect =
    "SELECT v.id, v.book_id, v.reader_id, v.created_at, v.expires_at, v.status, "
    "       b.title, b.isbn, r.name, r.reader_no "
    "FROM reservations v "
    "JOIN books b   ON b.id = v.book_id "
    "JOIN readers r ON r.id = v.reader_id ";

QString describeSqlError(const QSqlError &err)
{
    const QString text = err.text();
    if (text.contains(QStringLiteral("UNIQUE constraint failed")))
        return QStringLiteral("您已预约过这本书");
    if (text.contains(QStringLiteral("FOREIGN KEY constraint failed")))
        return QStringLiteral("图书或读者不存在");
    return text;
}

} // namespace

ReservationRepository::ReservationRepository(QSqlDatabase &db) : m_db(db) {}

Reservation ReservationRepository::fromQuery(const QSqlQuery &q)
{
    Reservation v;
    v.id         = q.value(0).toLongLong();
    v.bookId     = q.value(1).toLongLong();
    v.readerId   = q.value(2).toLongLong();
    v.createdAt  = q.value(3).toString();
    v.expiresAt  = q.value(4).toString();
    v.status     = q.value(5).toString();
    v.bookTitle  = q.value(6).toString();
    v.isbn       = q.value(7).toString();
    v.readerName = q.value(8).toString();
    v.readerNo   = q.value(9).toString();
    return v;
}

OperationResult ReservationRepository::insert(qint64 bookId, qint64 readerId,
                                              const QString &createdAt, const QString &expiresAt)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO reservations(book_id,reader_id,created_at,expires_at,status) "
        "VALUES(?,?,?,?,'ACTIVE')"));
    q.addBindValue(bookId);
    q.addBindValue(readerId);
    q.addBindValue(createdAt);
    q.addBindValue(expiresAt);
    if (!q.exec())
        return OperationResult::failure(describeSqlError(q.lastError()));
    return OperationResult::success(QString(), q.lastInsertId().toLongLong());
}

OperationResult ReservationRepository::findById(qint64 id, Reservation *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kSelect) + QStringLiteral("WHERE v.id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return OperationResult::failure(q.lastError().text());
    if (!q.next())
        return OperationResult::failure(QStringLiteral("预约记录不存在"));
    if (out)
        *out = fromQuery(q);
    return OperationResult::success(QString(), id);
}

QVector<Reservation> ReservationRepository::list(int limit) const
{
    // 未处理的排在前面，其余按预约时间倒序
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kSelect)
              + QStringLiteral("ORDER BY CASE v.status WHEN 'ACTIVE' THEN 0 ELSE 1 END, v.id DESC LIMIT ?"));
    q.addBindValue(limit);
    QVector<Reservation> out;
    if (q.exec()) {
        while (q.next())
            out.append(fromQuery(q));
    }
    return out;
}

QVector<Reservation> ReservationRepository::listOfReader(qint64 readerId, int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QString::fromUtf8(kSelect)
              + QStringLiteral("WHERE v.reader_id = ? ORDER BY v.id DESC LIMIT ?"));
    q.addBindValue(readerId);
    q.addBindValue(limit);
    QVector<Reservation> out;
    if (q.exec()) {
        while (q.next())
            out.append(fromQuery(q));
    }
    return out;
}

bool ReservationRepository::hasActive(qint64 readerId, qint64 bookId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM reservations WHERE reader_id = ? AND book_id = ? AND status = 'ACTIVE' LIMIT 1"));
    q.addBindValue(readerId);
    q.addBindValue(bookId);
    return q.exec() && q.next();
}

qint64 ReservationRepository::activeCountOfBook(qint64 bookId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM reservations WHERE book_id = ? AND status = 'ACTIVE'"));
    q.addBindValue(bookId);
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return 0;
}

qint64 ReservationRepository::activeCountOfReader(qint64 readerId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM reservations WHERE reader_id = ? AND status = 'ACTIVE'"));
    q.addBindValue(readerId);
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return 0;
}

bool ReservationRepository::fulfillActive(qint64 readerId, qint64 bookId, QString *error)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE reservations SET status = 'FULFILLED' "
        "WHERE reader_id = ? AND book_id = ? AND status = 'ACTIVE'"));
    q.addBindValue(readerId);
    q.addBindValue(bookId);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    return true; // 没有 ACTIVE 预约也算成功（读者可能没有预约过）
}

int ReservationRepository::cancel(qint64 id, QString *error)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE reservations SET status = 'CANCELLED' WHERE id = ? AND status = 'ACTIVE'"));
    q.addBindValue(id);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return -1;
    }
    return q.numRowsAffected();
}

int ReservationRepository::expireOverdue(const QString &asOf) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE reservations SET status = 'EXPIRED' WHERE status = 'ACTIVE' AND expires_at < ?"));
    q.addBindValue(asOf);
    if (!q.exec())
        return -1;
    return q.numRowsAffected();
}

} // namespace lib
