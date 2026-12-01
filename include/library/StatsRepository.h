#pragma once

#include "library/Entities.h"

#include <QPair>
#include <QSqlDatabase>
#include <QVector>

namespace lib {

class StatsRepository
{
public:
    explicit StatsRepository(QSqlDatabase &db);

    StatsSnapshot snapshot(const QString &asOf) const;
    QVector<QPair<QString, qint64>> categoryDistribution(int limit = 8) const;
    QVector<QPair<QString, qint64>> topBorrowedBooks(int limit = 8) const;

private:
    QSqlDatabase &m_db;
};

} // namespace lib
