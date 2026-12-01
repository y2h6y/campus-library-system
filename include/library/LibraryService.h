#pragma once

#include "library/BookRepository.h"
#include "library/Database.h"
#include "library/Entities.h"
#include "library/LoanRepository.h"
#include "library/ReaderRepository.h"
#include "library/StatsRepository.h"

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
 */
class LibraryService
{
public:
    explicit LibraryService(Database &db);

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

    Database         &m_db;
    BookRepository    m_books;
    ReaderRepository  m_readers;
    LoanRepository    m_loans;
    StatsRepository   m_stats;
    FaultPoint        m_fault = FaultPoint::None;
};

} // namespace lib
