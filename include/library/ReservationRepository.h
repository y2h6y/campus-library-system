#pragma once

#include "library/Entities.h"

#include <QSqlDatabase>
#include <QVector>

namespace lib {

/**
 * 预约记录数据访问。
 *
 * 预约不修改库存，因此不属于事务原语；但 fulfillActive / cancel / expire
 * 都使用带状态条件的 UPDATE，只对 ACTIVE 记录生效，避免重复操作。
 */
class ReservationRepository
{
public:
    explicit ReservationRepository(QSqlDatabase &db);

    /// 新增预约；违反“同一读者同一本书只能有一条 ACTIVE 预约”时返回失败
    OperationResult insert(qint64 bookId, qint64 readerId,
                           const QString &createdAt, const QString &expiresAt);

    OperationResult findById(qint64 id, Reservation *out) const;
    QVector<Reservation> list(int limit = 500) const;
    QVector<Reservation> listOfReader(qint64 readerId, int limit = 500) const;

    bool hasActive(qint64 readerId, qint64 bookId) const;
    qint64 activeCountOfBook(qint64 bookId) const;
    qint64 activeCountOfReader(qint64 readerId) const;

    /// 把该读者对这本书的 ACTIVE 预约置为 FULFILLED（借阅成功时在借阅事务内调用）
    bool fulfillActive(qint64 readerId, qint64 bookId, QString *error = nullptr);
    /// 取消：仅当状态仍为 ACTIVE 时生效，返回受影响行数
    int cancel(qint64 id, QString *error = nullptr);
    /// 把已过期的 ACTIVE 预约置为 EXPIRED，返回受影响行数
    int expireOverdue(const QString &asOf) const;

    static Reservation fromQuery(const QSqlQuery &q);

private:
    QSqlDatabase &m_db;
};

} // namespace lib
