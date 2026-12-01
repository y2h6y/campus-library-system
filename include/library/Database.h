#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QStringList>

namespace lib {

/**
 * 数据库连接与模式管理。
 *
 * 职责：
 *  - 打开 / 关闭 SQLite 连接（含 PRAGMA 配置）
 *  - 建立基础表结构（books / readers / loans）
 *  - 提供可切换的辅助索引（供实验对比“有索引 / 无索引”）
 *
 * 说明：界面层不直接持有连接，所有 SQL 都由数据访问层封装。
 */
class Database
{
public:
    explicit Database(const QString &connectionName = QStringLiteral("library-main"));
    ~Database();

    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    /// 打开数据库；path 为 ":memory:" 时使用内存库（跳过 WAL）
    bool open(const QString &path, QString *error = nullptr);
    void close();
    bool isOpen() const;

    QSqlDatabase &db() { return m_db; }
    const QString &path() const { return m_path; }

    /// 创建表、约束与必要索引（幂等）
    static bool ensureSchema(QSqlDatabase &db, QString *error = nullptr);

    /// 索引定义：名称 -> 建索引 SQL
    static const QVector<QPair<QString, QString>> &auxiliaryIndexes();

    /// 判断索引是否存在
    static bool hasIndex(QSqlDatabase &db, const QString &indexName, QString *error = nullptr);

    /// 开启 / 关闭辅助索引；返回实际操作是否成功
    static bool setIndexEnabled(QSqlDatabase &db, const QString &indexName,
                                bool enabled, QString *error = nullptr);

    /// 删除全部辅助索引（“无索引”基线）
    static bool dropAllAuxiliaryIndexes(QSqlDatabase &db, QString *error = nullptr);

private:
    QString      m_connectionName;
    QString      m_path;
    QSqlDatabase m_db;
    bool         m_open = false;
};

} // namespace lib
