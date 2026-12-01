#include "library/StatsRepository.h"

#include <QSqlQuery>
#include <QVariant>

namespace lib {

StatsRepository::StatsRepository(QSqlDatabase &db) : m_db(db) {}

StatsSnapshot StatsRepository::snapshot(const QString &asOf) const
{
    StatsSnapshot s;

    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral(
            "SELECT COUNT(*), COALESCE(SUM(total_copies),0), COALESCE(SUM(available_copies),0) FROM books"))
        && q.next()) {
        s.totalBookTitles = q.value(0).toLongLong();
        s.totalCopies     = q.value(1).toLongLong();
        s.availableCopies = q.value(2).toLongLong();
    }

    QSqlQuery q2(m_db);
    if (q2.exec(QStringLiteral(
            "SELECT COUNT(*), "
            "       SUM(CASE WHEN return_at IS NULL THEN 1 ELSE 0 END), "
            "       SUM(CASE WHEN return_at IS NOT NULL THEN 1 ELSE 0 END) "
            "FROM loans"))
        && q2.next()) {
        s.activeLoans   = q2.value(1).toLongLong();
        s.returnedLoans = q2.value(2).toLongLong();
    }

    QSqlQuery q3(m_db);
    q3.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM loans WHERE return_at IS NULL AND due_at < ?"));
    q3.addBindValue(asOf);
    if (q3.exec() && q3.next())
        s.overdueLoans = q3.value(0).toLongLong();

    QSqlQuery q4(m_db);
    if (q4.exec(QStringLiteral(
            "SELECT COUNT(*), SUM(CASE WHEN status = 'FROZEN' THEN 1 ELSE 0 END) FROM readers"))
        && q4.next()) {
        s.totalReaders  = q4.value(0).toLongLong();
        s.frozenReaders = q4.value(1).toLongLong();
    }

    return s;
}

QVector<QPair<QString, qint64>> StatsRepository::categoryDistribution(int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT category, COUNT(*) FROM books GROUP BY category ORDER BY COUNT(*) DESC LIMIT ?"));
    q.addBindValue(limit);
    QVector<QPair<QString, qint64>> out;
    if (q.exec()) {
        while (q.next())
            out.append({q.value(0).toString(), q.value(1).toLongLong()});
    }
    return out;
}

QVector<QPair<QString, qint64>> StatsRepository::topBorrowedBooks(int limit) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT b.title, COUNT(*) AS c FROM loans l JOIN books b ON b.id = l.book_id "
        "GROUP BY l.book_id ORDER BY c DESC LIMIT ?"));
    q.addBindValue(limit);
    QVector<QPair<QString, qint64>> out;
    if (q.exec()) {
        while (q.next())
            out.append({q.value(0).toString(), q.value(1).toLongLong()});
    }
    return out;
}

} // namespace lib
