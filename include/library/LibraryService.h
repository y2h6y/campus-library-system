#pragma once

#include "library/BookRepository.h"
#include "library/Database.h"
#include "library/Entities.h"
#include "library/LoanRepository.h"
#include "library/ReaderRepository.h"
#include "library/ReservationRepository.h"
#include "library/StatsRepository.h"
#include "library/UserRepository.h"

#include <optional>
namespace lib {

/// 故障注入点：仅用于一致性实验中模拟“事务中途失败”
enum class FaultPoint {
    None,
    AfterStockUpdate,   ///< 库存已扣减、借阅记录尚未写入时失败
    BeforeCommit,       ///< 借阅记录已写入、提交之前失败
    AfterReturnMarked,  ///< 归还状态已更新、库存尚未恢复时失败
};

/**
 * 业务逻辑层。
 *
 * 规则集中于此：
 *  - 借阅：读者有效 → 图书存在且有库存 → 无重复在借 → 事务内条件扣减库存 → 写记录 → 提交
 *  - 归还：记录有效且未归还 → 标记归还 → 恢复库存（上限保护）→ 提交
 *  - 删除：存在未归还记录时拒绝
 *
 * 界面层只能通过本类修改数据；库存字段不允许在界面层直接写入。
 *
 * 账号与权限：
 *  - 角色分为管理员（ADMIN）与读者（READER）；读者账号即读者证号，初始密码 123456。
 *  - 管理员拥有全部功能；读者只能检索图书、查看自己的借阅记录、修改自己的密码。
 *  - 权限在本类强制校验（而不只是隐藏界面按钮）：读者会话不能修改图书/读者、不能归还、不能确认预约；
 *    只能为自己借阅、预约、取消自己的预约、查看自己的记录。
 *  - 尚未调用 login() 的实例视为受信任的内部调用方（命令行工具、自动化测试），按管理员处理；
 *    图形界面启动时必须先登录，见 main.cpp。
 */
class LibraryService
{
public:
    explicit LibraryService(Database &db);

    // ---- 账号与会话 ----
    OperationResult login(const QString &username, const QString &password);
    void logout() { m_user.reset(); }
    bool loggedIn() const { return m_user.has_value(); }
    const User &currentUser() const;
    /// 管理员会话，或未登录的内部调用方
    bool isAdmin() const { return !m_user || m_user->isAdmin(); }
    OperationResult changePassword(const QString &oldPassword, const QString &newPassword);
    /// 管理员把某位读者的密码重置为初始密码（账号不存在时一并创建）
    OperationResult resetReaderPassword(qint64 readerId);

    // ---- 图书 ----
    OperationResult addBook(Book &book);
    OperationResult updateBook(const Book &book);
    OperationResult removeBook(qint64 id);
    QVector<Book> searchBooks(const BookFilter &filter, qint64 *totalCount = nullptr) const;

    // ---- 读者 ----
    OperationResult addReader(Reader &reader);
    OperationResult updateReader(const Reader &reader);
    OperationResult removeReader(qint64 id);
    QVector<Reader> searchReaders(const QString &keyword, int offset, int limit,
                                  qint64 *totalCount = nullptr) const;

    // ---- 借还 ----
    OperationResult borrowBook(qint64 bookId, qint64 readerId, int loanDays = 30);
    OperationResult returnLoan(qint64 loanId);

    // ---- 预约 ----
    /// 预约有效期（天）
    static int reservationHoldDays() { return 3; }
    /// 读者为自己预约，管理员可代读者预约
    OperationResult reserveBook(qint64 bookId, qint64 readerId);
    /// 读者取消自己的预约，管理员可取消任何预约
    OperationResult cancelReservation(qint64 reservationId);
    /// 管理员确认预约并转为借阅（库存不足时失败，预约继续等待）
    OperationResult fulfillReservation(qint64 reservationId);
    /// 管理员查看全部预约；读者只能查看自己的
    QVector<Reservation> reservations(int limit = 500) const;
    QVector<Reservation> readerReservations(qint64 readerId, int limit = 500) const;

    // ---- 查询与统计 ----
    QVector<Loan> activeLoans(int limit = 200) const;
    QVector<Loan> readerLoans(qint64 readerId, int limit = 200) const;
    QVector<Loan> overdueLoans(int limit = 200) const;
    QVector<Loan> recentLoans(int limit = 200) const;
    StatsSnapshot stats() const;
    QVector<QPair<QString, qint64>> categoryDistribution(int limit = 8) const;
    QVector<QPair<QString, qint64>> topBorrowedBooks(int limit = 8) const;

    OperationResult findBookById(qint64 id, Book *out) const;
    bool findBookByIsbn(const QString &isbn, Book *out) const;
    OperationResult findReaderById(qint64 id, Reader *out) const;
    bool findReaderByNo(const QString &readerNo, Reader *out) const;

    // ---- 实验支持 ----
    void setFaultInjection(FaultPoint point) { m_fault = point; }
    FaultPoint faultInjection() const { return m_fault; }

    Database &database() { return m_db; }

private:
    /// 在事务内触发一次真实的数据库错误（外键约束），随后回滚
    bool injectForeignKeyFailure(QString *error);
    /// 在事务内触发一次真实的 CHECK 约束错误，随后回滚
    bool injectCheckFailure(qint64 loanId, QString *error);

    /// 非管理员返回“权限不足”，管理员返回成功
    OperationResult requireAdmin() const;
    /// 管理员可访问任何读者；读者只能访问自己
    bool canAccessReader(qint64 readerId) const;

    /// 借阅事务本体：读者/图书校验 → 条件扣减 → 写记录 → 消掉该读者对此书的预约 → 提交
    OperationResult borrowInTransaction(qint64 bookId, qint64 readerId, int loanDays);

    Database         &m_db;
    BookRepository    m_books;
    ReaderRepository  m_readers;
    LoanRepository    m_loans;
    StatsRepository   m_stats;
    ReservationRepository m_reservations;
    UserRepository    m_users;
    std::optional<User> m_user;
    FaultPoint        m_fault = FaultPoint::None;
};

} // namespace lib
