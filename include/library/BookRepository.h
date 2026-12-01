#pragma once

#include "library/Entities.h"

#include <QSqlQuery>
#include <QVector>

namespace lib {

struct BookFilter {
    QString keyword;   ///< 题名/作者/ISBN 的包含式检索
    QString category;
    bool onlyAvailable = false;
    int offset = 0;
    int limit  = 100;
};

/**
 * 图书数据访问。全部使用参数化查询，禁止拼接字符串。
 */
class BookRepository
{
public:
    explicit BookRepository(QSqlDatabase &db);

    OperationResult insert(const Book &book);
    OperationResult update(const Book &book);
    OperationResult remove(qint64 id);

    /// 按主键读取；不存在时 ok=false
    OperationResult findById(qint64 id, Book *out) const;
    bool findByIsbn(const QString &isbn, Book *out) const;

    /// 条件查询（分页）
    QVector<Book> search(const BookFilter &filter, qint64 *totalCount = nullptr) const;

    qint64 countAll() const;

    /// 是否存在未归还借阅记录（删除前置校验）
    bool hasActiveLoans(qint64 bookId) const;

    /// 供基准测试直接使用：题名精确查询（走 idx_books_title 或全表扫描）
    QVector<qint64> findByExactTitle(const QString &title) const;
    /// 题名包含式模糊查询（预期无法利用普通索引）
    QVector<qint64> findByTitleContains(const QString &needle) const;

    static Book fromQuery(const QSqlQuery &q);

private:
    QSqlDatabase &m_db;
};

} // namespace lib
