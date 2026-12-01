#include "library/BookRepository.h"

#include <QDateTime>
#include <QSqlError>
#include <QVariant>

namespace lib {

namespace {

QString escapeLike(QString s)
{
    s.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    s.replace(QLatin1Char('%'), QStringLiteral("\\%"));
    s.replace(QLatin1Char('_'), QStringLiteral("\\_"));
    return s;
}

/// Qt 会把“null QString”绑定为 SQL NULL；对于 NOT NULL 的文本列必须先归一为空串
QString dbText(const QString &s)
{
    return s.isNull() ? QStringLiteral("") : s;
}

QString describeSqlError(const QSqlError &err)
{
    const QString text = err.text();
    if (text.contains(QStringLiteral("UNIQUE constraint failed")))
        return QStringLiteral("ISBN 已存在，或有重复的未归还借阅记录");
    if (text.contains(QStringLiteral("CHECK constraint failed")))
        return QStringLiteral("数据未通过完整性约束校验");
    return text;
}

} // namespace

BookRepository::BookRepository(QSqlDatabase &db) : m_db(db) {}

Book BookRepository::fromQuery(const QSqlQuery &q)
{
    Book b;
    b.id              = q.value(0).toLongLong();
    b.isbn            = q.value(1).toString();
    b.title           = q.value(2).toString();
    b.author          = q.value(3).toString();
    b.publisher       = q.value(4).toString();
    b.category        = q.value(5).toString();
    b.totalCopies     = q.value(6).toInt();
    b.availableCopies = q.value(7).toInt();
    b.createdAt       = q.value(8).toString();
    return b;
}

OperationResult BookRepository::insert(const Book &book)
{
    if (!book.valid())
        return OperationResult::failure(QStringLiteral("图书信息不完整：ISBN 与题名不能为空，总册数不能为负"));
    if (book.availableCopies < 0 || book.availableCopies > book.totalCopies)
        return OperationResult::failure(QStringLiteral("可借册数必须介于 0 与总册数之间"));

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO books(isbn,title,author,publisher,category,total_copies,available_copies,created_at) "
        "VALUES(?,?,?,?,?,?,?,?)"));
    q.addBindValue(book.isbn.trimmed());
    q.addBindValue(book.title.trimmed());
    q.addBindValue(dbText(book.author.trimmed()));
    q.addBindValue(dbText(book.publisher.trimmed()));
    q.addBindValue(dbText(book.category.trimmed()));
    q.addBindValue(book.totalCopies);
    q.addBindValue(book.availableCopies);
    q.addBindValue(book.createdAt.isEmpty()
                       ? QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                       : book.createdAt);

    if (!q.exec())
        return OperationResult::failure(QStringLiteral("新增图书失败：%1").arg(describeSqlError(q.lastError())));
    return OperationResult::success(QStringLiteral("图书《%1》已入库").arg(book.title), q.lastInsertId().toLongLong());
}

OperationResult BookRepository::update(const Book &book)
{
    if (book.id <= 0)
        return OperationResult::failure(QStringLiteral("缺少图书主键"));
    if (!book.valid())
        return OperationResult::failure(QStringLiteral("图书信息不完整"));
    if (book.availableCopies < 0 || book.availableCopies > book.totalCopies)
        return OperationResult::failure(QStringLiteral("可借册数必须介于 0 与总册数之间"));

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE books SET isbn=?, title=?, author=?, publisher=?, category=?, "
        "total_copies=?, available_copies=? WHERE id=?"));
    q.addBindValue(book.isbn.trimmed());
    q.addBindValue(book.title.trimmed());
    q.addBindValue(dbText(book.author.trimmed()));
    q.addBindValue(dbText(book.publisher.trimmed()));
    q.addBindValue(dbText(book.category.trimmed()));
    q.addBindValue(book.totalCopies);
    q.addBindValue(book.availableCopies);
    q.addBindValue(book.id);

    if (!q.exec())
        return OperationResult::failure(QStringLiteral("修改图书失败：%1").arg(describeSqlError(q.lastError())));
    if (q.numRowsAffected() == 0)
        return OperationResult::failure(QStringLiteral("图书不存在或内容未变化"));
    return OperationResult::success(QStringLiteral("图书信息已更新"), book.id);
}

OperationResult BookRepository::remove(qint64 id)
{
    if (hasActiveLoans(id))
        return OperationResult::failure(QStringLiteral("该图书仍有未归还记录，不允许删除"));

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM books WHERE id=?"));
    q.addBindValue(id);
    if (!q.exec())
        return OperationResult::failure(QStringLiteral("删除图书失败：%1").arg(describeSqlError(q.lastError())));
    if (q.numRowsAffected() == 0)
        return OperationResult::failure(QStringLiteral("图书不存在"));
    return OperationResult::success(QStringLiteral("图书已删除"), id);
}

OperationResult BookRepository::findById(qint64 id, Book *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id,isbn,title,author,publisher,category,total_copies,available_copies,created_at "
        "FROM books WHERE id=?"));
    q.addBindValue(id);
    if (!q.exec())
        return OperationResult::failure(q.lastError().text());
    if (!q.next())
        return OperationResult::failure(QStringLiteral("图书不存在"));
    if (out)
        *out = fromQuery(q);
    return OperationResult::success(QString(), id);
}

bool BookRepository::findByIsbn(const QString &isbn, Book *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id,isbn,title,author,publisher,category,total_copies,available_copies,created_at "
        "FROM books WHERE isbn=?"));
    q.addBindValue(isbn.trimmed());
    if (!q.exec() || !q.next())
        return false;
    if (out)
        *out = fromQuery(q);
    return true;
}

QVector<Book> BookRepository::search(const BookFilter &filter, qint64 *totalCount) const
{
    QString where = QStringLiteral(" WHERE 1=1");
    QVector<QVariant> binds;

    const QString kw = filter.keyword.trimmed();
    if (!kw.isEmpty()) {
        const QString pattern = QStringLiteral("%%%1%%").arg(escapeLike(kw));
        where += QStringLiteral(
            " AND (title LIKE ? ESCAPE '\\' OR author LIKE ? ESCAPE '\\' OR isbn LIKE ? ESCAPE '\\')");
        binds << pattern << pattern << pattern;
    }
    if (!filter.category.trimmed().isEmpty()) {
        where += QStringLiteral(" AND category = ?");
        binds << filter.category.trimmed();
    }
    if (filter.onlyAvailable)
        where += QStringLiteral(" AND available_copies > 0");

    if (totalCount) {
        QSqlQuery cq(m_db);
        cq.prepare(QStringLiteral("SELECT COUNT(*) FROM books") + where);
        for (const QVariant &v : binds)
            cq.addBindValue(v);
        if (cq.exec() && cq.next())
            *totalCount = cq.value(0).toLongLong();
    }

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
                  "SELECT id,isbn,title,author,publisher,category,total_copies,available_copies,created_at "
                  "FROM books")
              + where + QStringLiteral(" ORDER BY id LIMIT ? OFFSET ?"));
    for (const QVariant &v : binds)
        q.addBindValue(v);
    q.addBindValue(filter.limit > 0 ? filter.limit : 100);
    q.addBindValue(filter.offset > 0 ? filter.offset : 0);

    QVector<Book> result;
    if (q.exec()) {
        while (q.next())
            result.append(fromQuery(q));
    }
    return result;
}

qint64 BookRepository::countAll() const
{
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM books")) && q.next())
        return q.value(0).toLongLong();
    return 0;
}

bool BookRepository::hasActiveLoans(qint64 bookId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM loans WHERE book_id = ? AND return_at IS NULL LIMIT 1"));
    q.addBindValue(bookId);
    return q.exec() && q.next();
}

QVector<qint64> BookRepository::findByExactTitle(const QString &title) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id FROM books WHERE title = ?"));
    q.addBindValue(title);
    QVector<qint64> ids;
    if (q.exec()) {
        while (q.next())
            ids.append(q.value(0).toLongLong());
    }
    return ids;
}

QVector<qint64> BookRepository::findByTitleContains(const QString &needle) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id FROM books WHERE title LIKE ?"));
    q.addBindValue(QStringLiteral("%%%1%%").arg(escapeLike(needle)));
    QVector<qint64> ids;
    if (q.exec()) {
        while (q.next())
            ids.append(q.value(0).toLongLong());
    }
    return ids;
}

} // namespace lib
