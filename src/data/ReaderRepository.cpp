#include "library/ReaderRepository.h"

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

/// Qt 会把“null QString”绑定为 SQL NULL；NOT NULL 列需要先归一为空串
QString dbText(const QString &s)
{
    return s.isNull() ? QStringLiteral("") : s;
}

QString describeSqlError(const QSqlError &err)
{
    const QString text = err.text();
    if (text.contains(QStringLiteral("UNIQUE constraint failed")))
        return QStringLiteral("读者证号已存在");
    if (text.contains(QStringLiteral("CHECK constraint failed")))
        return QStringLiteral("数据未通过完整性约束校验");
    return text;
}

} // namespace

ReaderRepository::ReaderRepository(QSqlDatabase &db) : m_db(db) {}

Reader ReaderRepository::fromQuery(const QSqlQuery &q)
{
    Reader r;
    r.id        = q.value(0).toLongLong();
    r.readerNo  = q.value(1).toString();
    r.name      = q.value(2).toString();
    r.type      = q.value(3).toString();
    r.department= q.value(4).toString();
    r.status    = q.value(5).toString();
    r.createdAt = q.value(6).toString();
    return r;
}

OperationResult ReaderRepository::insert(const Reader &reader)
{
    if (!reader.valid())
        return OperationResult::failure(QStringLiteral("读者信息不完整：读者证号与姓名不能为空"));

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO readers(reader_no,name,type,department,status,created_at) VALUES(?,?,?,?,?,?)"));
    q.addBindValue(reader.readerNo.trimmed());
    q.addBindValue(reader.name.trimmed());
    q.addBindValue(reader.type.isEmpty() ? QStringLiteral("学生") : reader.type);
    q.addBindValue(dbText(reader.department.trimmed()));
    q.addBindValue(reader.status.isEmpty() ? Reader::statusActive() : reader.status);
    q.addBindValue(reader.createdAt.isEmpty()
                       ? QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                       : reader.createdAt);

    if (!q.exec())
        return OperationResult::failure(QStringLiteral("新增读者失败：%1").arg(describeSqlError(q.lastError())));
    return OperationResult::success(QStringLiteral("读者 %1 已登记").arg(reader.name),
                                    q.lastInsertId().toLongLong());
}

OperationResult ReaderRepository::update(const Reader &reader)
{
    if (reader.id <= 0)
        return OperationResult::failure(QStringLiteral("缺少读者主键"));
    if (!reader.valid())
        return OperationResult::failure(QStringLiteral("读者信息不完整"));

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "UPDATE readers SET reader_no=?, name=?, type=?, department=?, status=? WHERE id=?"));
    q.addBindValue(reader.readerNo.trimmed());
    q.addBindValue(reader.name.trimmed());
    q.addBindValue(reader.type);
    q.addBindValue(dbText(reader.department.trimmed()));
    q.addBindValue(reader.status);
    q.addBindValue(reader.id);

    if (!q.exec())
        return OperationResult::failure(QStringLiteral("修改读者失败：%1").arg(describeSqlError(q.lastError())));
    if (q.numRowsAffected() == 0)
        return OperationResult::failure(QStringLiteral("读者不存在"));
    return OperationResult::success(QStringLiteral("读者信息已更新"), reader.id);
}

OperationResult ReaderRepository::remove(qint64 id)
{
    if (hasActiveLoans(id))
        return OperationResult::failure(QStringLiteral("该读者仍有未归还图书，不允许删除"));

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("DELETE FROM readers WHERE id=?"));
    q.addBindValue(id);
    if (!q.exec())
        return OperationResult::failure(QStringLiteral("删除读者失败：%1").arg(describeSqlError(q.lastError())));
    if (q.numRowsAffected() == 0)
        return OperationResult::failure(QStringLiteral("读者不存在"));
    return OperationResult::success(QStringLiteral("读者已删除"), id);
}

OperationResult ReaderRepository::findById(qint64 id, Reader *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id,reader_no,name,type,department,status,created_at FROM readers WHERE id=?"));
    q.addBindValue(id);
    if (!q.exec())
        return OperationResult::failure(q.lastError().text());
    if (!q.next())
        return OperationResult::failure(QStringLiteral("读者不存在"));
    if (out)
        *out = fromQuery(q);
    return OperationResult::success(QString(), id);
}

bool ReaderRepository::findByNo(const QString &readerNo, Reader *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT id,reader_no,name,type,department,status,created_at FROM readers WHERE reader_no=?"));
    q.addBindValue(readerNo.trimmed());
    if (!q.exec() || !q.next())
        return false;
    if (out)
        *out = fromQuery(q);
    return true;
}

QVector<Reader> ReaderRepository::search(const QString &keyword, int offset, int limit,
                                         qint64 *totalCount) const
{
    QString where = QStringLiteral(" WHERE 1=1");
    QVector<QVariant> binds;
    const QString kw = keyword.trimmed();
    if (!kw.isEmpty()) {
        const QString pattern = QStringLiteral("%%%1%%").arg(escapeLike(kw));
        where += QStringLiteral(
            " AND (reader_no LIKE ? ESCAPE '\\' OR name LIKE ? ESCAPE '\\' OR department LIKE ? ESCAPE '\\')");
        binds << pattern << pattern << pattern;
    }

    if (totalCount) {
        QSqlQuery cq(m_db);
        cq.prepare(QStringLiteral("SELECT COUNT(*) FROM readers") + where);
        for (const QVariant &v : binds)
            cq.addBindValue(v);
        if (cq.exec() && cq.next())
            *totalCount = cq.value(0).toLongLong();
    }

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
                  "SELECT id,reader_no,name,type,department,status,created_at FROM readers")
              + where + QStringLiteral(" ORDER BY id LIMIT ? OFFSET ?"));
    for (const QVariant &v : binds)
        q.addBindValue(v);
    q.addBindValue(limit > 0 ? limit : 100);
    q.addBindValue(offset > 0 ? offset : 0);

    QVector<Reader> result;
    if (q.exec()) {
        while (q.next())
            result.append(fromQuery(q));
    }
    return result;
}

qint64 ReaderRepository::countAll() const
{
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM readers")) && q.next())
        return q.value(0).toLongLong();
    return 0;
}

bool ReaderRepository::hasActiveLoans(qint64 readerId) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM loans WHERE reader_id = ? AND return_at IS NULL LIMIT 1"));
    q.addBindValue(readerId);
    return q.exec() && q.next();
}

} // namespace lib
