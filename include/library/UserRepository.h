#pragma once

#include "library/Entities.h"

#include <QSqlDatabase>
#include <QString>

namespace lib {

/**
 * 账号数据访问层。
 *
 * 密码从不明文保存：存储格式为 "pbkdf2-sha256$迭代次数$盐(hex)$摘要(hex)"，
 * 每个账号使用独立的随机盐，校验时使用常数时间比较。
 */
class UserRepository
{
public:
    explicit UserRepository(QSqlDatabase &db);

    /// 读者账号的初始密码
    static QString defaultReaderPassword() { return QStringLiteral("123456"); }
    /// 内置管理员账号（首次运行时自动创建，建议登录后修改密码）
    static QString defaultAdminUsername()  { return QStringLiteral("admin"); }
    static QString defaultAdminPassword()  { return QStringLiteral("admin123"); }
    /// 新密码的最短长度
    static int minPasswordLength() { return 6; }

    static QString hashPassword(const QString &password);
    static bool    verifyPassword(const QString &password, const QString &stored);

    /// 不存在任何管理员时创建内置管理员
    bool ensureDefaultAdmin(QString *error = nullptr);

    OperationResult createReaderAccount(qint64 readerId, const QString &readerNo,
                                        const QString &password = defaultReaderPassword());

    /// 按登录名查找；storedHash 非空时同时返回已保存的密码哈希
    bool findByUsername(const QString &username, User *out, QString *storedHash = nullptr) const;
    bool findByReaderId(qint64 readerId, User *out) const;

    OperationResult setPassword(qint64 userId, const QString &newPassword);
    /// 读者证号变更后同步登录名（该读者没有账号时无操作）
    OperationResult renameForReader(qint64 readerId, const QString &newUsername);

private:
    QSqlDatabase &m_db;
};

} // namespace lib
