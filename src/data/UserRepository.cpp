#include "library/UserRepository.h"

#include <QByteArray>
#include <QDateTime>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>

namespace lib {

namespace {

constexpr int kPbkdf2Iterations = 10000;
constexpr int kSaltBytes        = 16;

QString nowString()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

/// PBKDF2-HMAC-SHA256（RFC 8018），输出 32 字节，即只需要第 1 个分组
QByteArray pbkdf2Sha256(const QByteArray &password, const QByteArray &salt, int iterations)
{
    QByteArray block = salt;
    block.append(char(0)).append(char(0)).append(char(0)).append(char(1)); // INT(1)
    QByteArray u = QMessageAuthenticationCode::hash(block, password, QCryptographicHash::Sha256);
    QByteArray t = u;
    for (int i = 1; i < iterations; ++i) {
        u = QMessageAuthenticationCode::hash(u, password, QCryptographicHash::Sha256);
        for (int j = 0; j < t.size(); ++j)
            t[j] = static_cast<char>(static_cast<unsigned char>(t[j]) ^ static_cast<unsigned char>(u[j]));
    }
    return t;
}

QByteArray randomSalt()
{
    QByteArray salt;
    salt.reserve(kSaltBytes);
    for (int i = 0; i < kSaltBytes; i += 4) {
        const quint32 v = QRandomGenerator::system()->generate();
        for (int k = 0; k < 4 && salt.size() < kSaltBytes; ++k)
            salt.append(static_cast<char>((v >> (8 * k)) & 0xFF));
    }
    return salt;
}

bool constantTimeEqual(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return diff == 0;
}

QString describeSqlError(const QSqlError &err)
{
    const QString text = err.text();
    if (text.contains(QStringLiteral("UNIQUE constraint failed")))
        return QStringLiteral("登录名已被占用");
    return text;
}

} // namespace

UserRepository::UserRepository(QSqlDatabase &db) : m_db(db) {}

QString UserRepository::hashPassword(const QString &password)
{
    const QByteArray salt = randomSalt();
    const QByteArray digest = pbkdf2Sha256(password.toUtf8(), salt, kPbkdf2Iterations);
    return QStringLiteral("pbkdf2-sha256$%1$%2$%3")
        .arg(kPbkdf2Iterations)
        .arg(QString::fromLatin1(salt.toHex()), QString::fromLatin1(digest.toHex()));
}

bool UserRepository::verifyPassword(const QString &password, const QString &stored)
{
    const QStringList parts = stored.split(QLatin1Char('$'));
    if (parts.size() != 4 || parts.at(0) != QStringLiteral("pbkdf2-sha256"))
        return false;
    bool ok = false;
    const int iterations = parts.at(1).toInt(&ok);
    if (!ok || iterations <= 0)
        return false;
    const QByteArray salt     = QByteArray::fromHex(parts.at(2).toLatin1());
    const QByteArray expected = QByteArray::fromHex(parts.at(3).toLatin1());
    return constantTimeEqual(pbkdf2Sha256(password.toUtf8(), salt, iterations), expected);
}

bool UserRepository::ensureDefaultAdmin(QString *error)
{
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT 1 FROM users WHERE role='ADMIN' LIMIT 1"))) {
        if (error)
            *error = q.lastError().text();
        return false;
    }
    if (q.next())
        return true;

    QSqlQuery ins(m_db);
    ins.prepare(QStringLiteral(
        "INSERT INTO users(username,password_hash,role,reader_id,created_at) "
        "VALUES(?,?,'ADMIN',NULL,?)"));
    ins.addBindValue(defaultAdminUsername());
    ins.addBindValue(hashPassword(defaultAdminPassword()));
    ins.addBindValue(nowString());
    if (!ins.exec()) {
        if (error)
            *error = ins.lastError().text();
        return false;
    }
    return true;
}

OperationResult UserRepository::createReaderAccount(qint64 readerId, const QString &readerNo,
                                                    const QString &password)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO users(username,password_hash,role,reader_id,created_at) "
        "VALUES(?,?,'READER',?,?)"));
    q.addBindValue(readerNo.trimmed());
    q.addBindValue(hashPassword(password));
    q.addBindValue(readerId);
    q.addBindValue(nowString());
    if (!q.exec())
        return OperationResult::failure(describeSqlError(q.lastError()));
    return OperationResult::success(QString(), q.lastInsertId().toLongLong());
}

bool UserRepository::findByUsername(const QString &username, User *out, QString *storedHash) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT u.id,u.username,u.role,COALESCE(u.reader_id,0),COALESCE(r.name,'管理员'),u.password_hash "
        "FROM users u LEFT JOIN readers r ON r.id = u.reader_id WHERE u.username = ?"));
    q.addBindValue(username);
    if (!q.exec() || !q.next())
        return false;
    if (out) {
        out->id          = q.value(0).toLongLong();
        out->username    = q.value(1).toString();
        out->role        = q.value(2).toString();
        out->readerId    = q.value(3).toLongLong();
        out->displayName = q.value(4).toString();
    }
    if (storedHash)
        *storedHash = q.value(5).toString();
    return true;
}

bool UserRepository::findByReaderId(qint64 readerId, User *out) const
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT username FROM users WHERE reader_id = ?"));
    q.addBindValue(readerId);
    if (!q.exec() || !q.next())
        return false;
    return findByUsername(q.value(0).toString(), out);
}

OperationResult UserRepository::setPassword(qint64 userId, const QString &newPassword)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE users SET password_hash = ? WHERE id = ?"));
    q.addBindValue(hashPassword(newPassword));
    q.addBindValue(userId);
    if (!q.exec())
        return OperationResult::failure(q.lastError().text());
    if (q.numRowsAffected() != 1)
        return OperationResult::failure(QStringLiteral("账号不存在"));
    return OperationResult::success(QString(), userId);
}

OperationResult UserRepository::renameForReader(qint64 readerId, const QString &newUsername)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE users SET username = ? WHERE reader_id = ?"));
    q.addBindValue(newUsername.trimmed());
    q.addBindValue(readerId);
    if (!q.exec())
        return OperationResult::failure(describeSqlError(q.lastError()));
    return OperationResult::success();
}

} // namespace lib
