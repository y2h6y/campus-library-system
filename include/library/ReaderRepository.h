#pragma once

#include "library/Entities.h"

#include <QSqlQuery>
#include <QVector>

namespace lib {

class ReaderRepository
{
public:
    explicit ReaderRepository(QSqlDatabase &db);

    OperationResult insert(const Reader &reader);
    OperationResult update(const Reader &reader);
    OperationResult remove(qint64 id);

    OperationResult findById(qint64 id, Reader *out) const;
    bool findByNo(const QString &readerNo, Reader *out) const;

    QVector<Reader> search(const QString &keyword, int offset, int limit, qint64 *totalCount = nullptr) const;
    qint64 countAll() const;

    bool hasActiveLoans(qint64 readerId) const;

    static Reader fromQuery(const QSqlQuery &q);

private:
    QSqlDatabase &m_db;
};

} // namespace lib
