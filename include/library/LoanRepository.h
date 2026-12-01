#pragma once

#include "library/Entities.h"

#include <QSqlQuery>
#include <QVector>

namespace lib {

/**
 * 借阅记录数据访问。
 *
 * 注意：insertLoan / markReturned / decrementStock / incrementStock 属于事务原语，
 * 只能由业务层（LibraryService）在显式事务中组合调用，界面层不得直接使用。
 */
class LoanRepository
{
public:
    explicit LoanRepository(QSqlDatabase &db);

    QVector<Loan> activeLoans(int limit = 200) const;
    QVector<Loan> loansOfReader(qint64 readerId, int limit = 200) const;
    QVector<Loan> overdueLoans(const QString &asOf, int limit = 200) const;
    QVector<Loan> recentLoans(int limit = 200) const;

    OperationResult findById(qint64 id, Loan *out) const;
    bool hasActiveLoan(qint64 readerId, qint64 bookId) const;

    qint64 activeLoanCount() const;
    qint64 activeLoanCountOfBook(qint64 bookId) const;

    // ---- 事务原语 ----
    /// 条件扣减库存：仅当 available_copies > 0 时生效，返回是否成功
    bool decrementStock(qint64 bookId, QString *error);
    /// 归还时恢复库存：仅当 available_copies < total_copies 时生效，防止重复归还重复增加
    bool incrementStock(qint64 bookId, QString *error);

    /// 写入借阅记录；失败（如违反唯一约束）时返回 false 并给出错误
    bool insertLoan(qint64 bookId, qint64 readerId,
                    const QString &borrowAt, const QString &dueAt,
                    qint64 *newId, QString *error);

    /// 更新归还状态；仅当归还前状态为 BORROWED 时生效，返回受影响行数
    int markReturned(qint64 loanId, const QString &returnAt, QString *error);

    static Loan fromQuery(const QSqlQuery &q);

private:
    QSqlDatabase &m_db;
};

} // namespace lib
