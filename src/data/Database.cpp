#include "library/Database.h"

#include <QDebug>
#include <QPair>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QVector>

namespace lib {

namespace {

QStringList schemaStatements()
{
    return {
        // 图书表：isbn 唯一，总册数/可借册数均不可为负
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS books ("
            "  id               INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  isbn             TEXT    NOT NULL UNIQUE,"
            "  title            TEXT    NOT NULL,"
            "  author           TEXT    NOT NULL DEFAULT '',"
            "  publisher        TEXT    NOT NULL DEFAULT '',"
            "  category         TEXT    NOT NULL DEFAULT '',"
            "  total_copies     INTEGER NOT NULL CHECK (total_copies >= 0),"
            "  available_copies INTEGER NOT NULL CHECK (available_copies >= 0),"
            "  created_at       TEXT    NOT NULL,"
            "  CHECK (available_copies <= total_copies)"
            ")"),
        // 读者表：reader_no 唯一；status 限定取值
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS readers ("
            "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  reader_no   TEXT    NOT NULL UNIQUE,"
            "  name        TEXT    NOT NULL,"
            "  type        TEXT    NOT NULL DEFAULT '学生',"
            "  department  TEXT    NOT NULL DEFAULT '',"
            "  status      TEXT    NOT NULL DEFAULT 'ACTIVE' CHECK (status IN ('ACTIVE','FROZEN')),"
            "  created_at  TEXT    NOT NULL"
            ")"),
        // 借阅记录表：外键约束 + 状态约束
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS loans ("
            "  id         INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  book_id    INTEGER NOT NULL REFERENCES books(id)   ON DELETE RESTRICT,"
            "  reader_id  INTEGER NOT NULL REFERENCES readers(id) ON DELETE RESTRICT,"
            "  borrow_at  TEXT    NOT NULL,"
            "  due_at     TEXT    NOT NULL,"
            "  return_at  TEXT,"
            "  status     TEXT    NOT NULL CHECK (status IN ('BORROWED','RETURNED')),"
            "  CHECK ((status = 'BORROWED' AND return_at IS NULL) OR"
            "         (status = 'RETURNED' AND return_at IS NOT NULL)),"
            "  CHECK (due_at >= borrow_at)"
            ")"),
        // 预约表：读者对图书的借阅请求。预约不锁库存，管理员确认时若已无库存则确认失败。
        // 外键级联删除：图书/读者被删除时，其历史预约一并清理（未处理的预约由业务层先拦截）。
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS reservations ("
            "  id         INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  book_id    INTEGER NOT NULL REFERENCES books(id)   ON DELETE CASCADE,"
            "  reader_id  INTEGER NOT NULL REFERENCES readers(id) ON DELETE CASCADE,"
            "  created_at TEXT    NOT NULL,"
            "  expires_at TEXT    NOT NULL,"
            "  status     TEXT    NOT NULL DEFAULT 'ACTIVE' "
            "             CHECK (status IN ('ACTIVE','FULFILLED','CANCELLED','EXPIRED')),"
            "  CHECK (expires_at >= created_at)"
            ")"),
        // 同一读者对同一本书只能有一条未处理的预约（数据库级兜底）
        QStringLiteral(
            "CREATE UNIQUE INDEX IF NOT EXISTS ux_reservations_active "
            "ON reservations(reader_id, book_id) WHERE status = 'ACTIVE'"),
        // 登录账号表：管理员（不关联读者）或读者账号（关联且仅关联一位读者）。
        // 密码只保存加盐迭代哈希；读者被删除时其账号一并级联删除。
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS users ("
            "  id            INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  username      TEXT    NOT NULL UNIQUE,"
            "  password_hash TEXT    NOT NULL,"
            "  role          TEXT    NOT NULL CHECK (role IN ('ADMIN','READER')),"
            "  reader_id     INTEGER REFERENCES readers(id) ON DELETE CASCADE,"
            "  created_at    TEXT    NOT NULL,"
            "  CHECK ((role = 'ADMIN' AND reader_id IS NULL) OR"
            "         (role = 'READER' AND reader_id IS NOT NULL))"
            ")"),
        // 一位读者最多对应一个账号
        QStringLiteral(
            "CREATE UNIQUE INDEX IF NOT EXISTS ux_users_reader "
            "ON users(reader_id) WHERE reader_id IS NOT NULL"),
        // 同一读者对同一本书不允许存在两条未归还记录（重复提交的数据库级兜底）
        QStringLiteral(
            "CREATE UNIQUE INDEX IF NOT EXISTS ux_loans_active "
            "ON loans(reader_id, book_id) WHERE return_at IS NULL"),
    };
}

} // namespace

Database::Database(const QString &connectionName)
    : m_connectionName(connectionName)
{
}

Database::~Database()
{
    close();
}

bool Database::open(const QString &path, QString *error)
{
    close();

    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(path);
    if (!m_db.open()) {
        if (error)
            *error = QStringLiteral("无法打开数据库 %1：%2").arg(path, m_db.lastError().text());
        m_db = QSqlDatabase();
        if (QSqlDatabase::contains(m_connectionName))
            QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }

    QSqlQuery pragma(m_db);
    pragma.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    pragma.exec(QStringLiteral("PRAGMA busy_timeout = 5000"));
    pragma.exec(QStringLiteral("PRAGMA synchronous = NORMAL"));
    if (path != QStringLiteral(":memory:"))
        pragma.exec(QStringLiteral("PRAGMA journal_mode = WAL"));

    if (!ensureSchema(m_db, error)) {
        close();
        return false;
    }

    m_path = path;
    m_open = true;
    return true;
}

void Database::close()
{
    if (m_db.isValid()) {
        if (m_db.isOpen())
            m_db.close();
    }
    m_db = QSqlDatabase();
    if (QSqlDatabase::contains(m_connectionName))
        QSqlDatabase::removeDatabase(m_connectionName);
    m_open  = false;
    m_path.clear();
}

bool Database::isOpen() const
{
    return m_open && m_db.isOpen();
}

bool Database::ensureSchema(QSqlDatabase &db, QString *error)
{
    const QStringList stmts = schemaStatements();
    for (const QString &sql : stmts) {
        QSqlQuery q(db);
        if (!q.exec(sql)) {
            if (error)
                *error = QStringLiteral("建表失败：%1\nSQL: %2").arg(q.lastError().text(), sql);
            return false;
        }
    }
    return true;
}

const QVector<QPair<QString, QString>> &Database::auxiliaryIndexes()
{
    static const QVector<QPair<QString, QString>> indexes = {
        {QStringLiteral("idx_books_title"),
         QStringLiteral("CREATE INDEX IF NOT EXISTS idx_books_title ON books(title)")},
        {QStringLiteral("idx_books_author"),
         QStringLiteral("CREATE INDEX IF NOT EXISTS idx_books_author ON books(author)")},
        {QStringLiteral("idx_books_category"),
         QStringLiteral("CREATE INDEX IF NOT EXISTS idx_books_category ON books(category)")},
        {QStringLiteral("idx_loans_reader"),
         QStringLiteral("CREATE INDEX IF NOT EXISTS idx_loans_reader ON loans(reader_id)")},
        {QStringLiteral("idx_loans_book"),
         QStringLiteral("CREATE INDEX IF NOT EXISTS idx_loans_book ON loans(book_id)")},
    };
    return indexes;
}

bool Database::hasIndex(QSqlDatabase &db, const QString &indexName, QString *error)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM sqlite_master WHERE type = 'index' AND name = ?1"));
    q.addBindValue(indexName);
    if (!q.exec()) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    return q.next();
}

bool Database::setIndexEnabled(QSqlDatabase &db, const QString &indexName,
                               bool enabled, QString *error)
{
    QString createSql;
    for (const auto &pair : auxiliaryIndexes()) {
        if (pair.first == indexName) {
            createSql = pair.second;
            break;
        }
    }
    if (createSql.isEmpty()) {
        if (error)
            *error = QStringLiteral("未知索引：%1").arg(indexName);
        return false;
    }

    QSqlQuery q(db);
    const QString sql = enabled
        ? createSql
        : QStringLiteral("DROP INDEX IF EXISTS %1").arg(indexName);
    if (!q.exec(sql)) {
        if (error)
            *error = QStringLiteral("切换索引 %1 失败：%2").arg(indexName, q.lastError().text());
        return false;
    }
    return true;
}

bool Database::dropAllAuxiliaryIndexes(QSqlDatabase &db, QString *error)
{
    for (const auto &pair : auxiliaryIndexes()) {
        if (!setIndexEnabled(db, pair.first, false, error))
            return false;
    }
    return true;
}

} // namespace lib
