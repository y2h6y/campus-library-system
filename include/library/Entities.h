#pragma once

#include <QString>
#include <QVector>

namespace lib {

/// 图书实体（对应 books 表）
struct Book {
    qint64  id              = 0;
    QString isbn;           ///< 国际标准书号，唯一
    QString title;          ///< 题名
    QString author;         ///< 作者
    QString publisher;      ///< 出版社
    QString category;       ///< 分类
    int     totalCopies     = 0;  ///< 馆藏总册数
    int     availableCopies = 0;  ///< 当前可借册数
    QString createdAt;      ///< ISO-8601 时间串

    bool borrowable() const { return availableCopies > 0; }
    bool valid() const { return !isbn.trimmed().isEmpty() && !title.trimmed().isEmpty() && totalCopies >= 0; }
};

/// 读者实体（对应 readers 表）
struct Reader {
    qint64  id = 0;
    QString readerNo;       ///< 读者证号，唯一
    QString name;
    QString type;           ///< 学生 / 教师
    QString department;     ///< 院系
    QString status;         ///< ACTIVE / FROZEN
    QString createdAt;

    bool active() const { return status == QStringLiteral("ACTIVE"); }
    bool valid() const { return !readerNo.trimmed().isEmpty() && !name.trimmed().isEmpty(); }
    static QString statusActive()   { return QStringLiteral("ACTIVE"); }
    static QString statusFrozen()   { return QStringLiteral("FROZEN"); }
};

/// 借阅记录实体（对应 loans 表）
struct Loan {
    qint64  id       = 0;
    qint64  bookId   = 0;
    qint64  readerId = 0;
    QString borrowAt;       ///< 借出时间
    QString dueAt;          ///< 应还时间
    QString returnAt;       ///< 归还时间，未归还为空
    QString status;         ///< BORROWED / RETURNED

    // 联表查询时填充，便于界面直接展示
    QString bookTitle;
    QString isbn;
    QString readerName;
    QString readerNo;

    bool active() const { return returnAt.isEmpty() && status == QStringLiteral("BORROWED"); }
    static QString statusBorrowed() { return QStringLiteral("BORROWED"); }
    static QString statusReturned() { return QStringLiteral("RETURNED"); }
};

/// 预约记录（对应 reservations 表）：读者对某本书的借阅请求
struct Reservation {
    qint64  id = 0;
    qint64  bookId = 0;
    qint64  readerId = 0;
    QString createdAt;       ///< 预约时间
    QString expiresAt;       ///< 有效期至；过期后自动变为 EXPIRED
    QString status;          ///< ACTIVE / FULFILLED / CANCELLED / EXPIRED

    // 联表查询时填充
    QString bookTitle;
    QString isbn;
    QString readerName;
    QString readerNo;

    bool active() const { return status == statusActive(); }
    static QString statusActive()    { return QStringLiteral("ACTIVE"); }
    static QString statusFulfilled() { return QStringLiteral("FULFILLED"); }
    static QString statusCancelled() { return QStringLiteral("CANCELLED"); }
    static QString statusExpired()   { return QStringLiteral("EXPIRED"); }
};

/// 登录账号（对应 users 表）：管理员，或与某位读者绑定的读者账号
struct User {
    qint64  id = 0;
    QString username;       ///< 登录名；读者账号即读者证号
    QString role;           ///< ADMIN / READER
    qint64  readerId = 0;   ///< 读者账号关联的读者主键；管理员为 0
    QString displayName;    ///< 界面展示用名称（读者姓名 / “管理员”）

    bool isAdmin() const  { return role == roleAdmin(); }
    bool isReader() const { return role == roleReader(); }
    static QString roleAdmin()  { return QStringLiteral("ADMIN"); }
    static QString roleReader() { return QStringLiteral("READER"); }
};

/// 业务操作的统一返回值：成功标志 + 面向用户的中文提示
struct OperationResult {
    bool    ok = false;
    QString message;
    qint64  id = 0;

    static OperationResult success(const QString &msg = QString(), qint64 id = 0)
    {
        return {true, msg, id};
    }
    static OperationResult failure(const QString &msg)
    {
        return {false, msg, 0};
    }
};

/// 统计快照
struct StatsSnapshot {
    qint64 totalBookTitles   = 0;
    qint64 totalCopies       = 0;
    qint64 availableCopies   = 0;
    qint64 activeLoans       = 0;
    qint64 overdueLoans      = 0;
    qint64 totalReaders      = 0;
    qint64 frozenReaders     = 0;
    qint64 returnedLoans     = 0;
};

} // namespace lib
