#include "LoanPage.h"

#include "library/LibraryService.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

LoanPage::LoanPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    // ---- 借阅表单 ----
    auto *borrowBox = new QGroupBox(QStringLiteral("借阅登记"), this);
    m_readerNo = new QLineEdit(this);
    m_readerNo->setPlaceholderText(QStringLiteral("读者证号"));
    m_isbn = new QLineEdit(this);
    m_isbn->setPlaceholderText(QStringLiteral("图书 ISBN"));
    m_days = new QSpinBox(this);
    m_days->setRange(1, 365);
    m_days->setValue(30);
    m_days->setSuffix(QStringLiteral(" 天"));

    auto *borrowBtn = new QPushButton(QStringLiteral("借阅"), this);
    borrowBtn->setDefault(true);

    auto *borrowLayout = new QHBoxLayout(borrowBox);
    borrowLayout->addWidget(new QLabel(QStringLiteral("读者证号："), this));
    borrowLayout->addWidget(m_readerNo, 1);
    borrowLayout->addWidget(new QLabel(QStringLiteral("ISBN："), this));
    borrowLayout->addWidget(m_isbn, 1);
    borrowLayout->addWidget(new QLabel(QStringLiteral("借期："), this));
    borrowLayout->addWidget(m_days);
    borrowLayout->addWidget(borrowBtn);

    // ---- 在借清单 ----
    auto *tableBox = new QGroupBox(QStringLiteral("在借清单（未归还）"), this);
    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({QStringLiteral("记录号"), QStringLiteral("读者证号"),
                                        QStringLiteral("读者"), QStringLiteral("ISBN"),
                                        QStringLiteral("题名"), QStringLiteral("借出时间"),
                                        QStringLiteral("应还时间")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);

    auto *returnBtn = new QPushButton(QStringLiteral("归还所选记录"), this);
    m_summary = new QLabel(this);

    auto *tableFoot = new QHBoxLayout;
    tableFoot->addWidget(m_summary, 1);
    tableFoot->addWidget(returnBtn);

    auto *tableLayout = new QVBoxLayout(tableBox);
    tableLayout->addWidget(m_table, 1);
    tableLayout->addLayout(tableFoot);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(borrowBox);
    layout->addWidget(tableBox, 1);

    connect(borrowBtn, &QPushButton::clicked, this, &LoanPage::onBorrow);
    connect(m_isbn, &QLineEdit::returnPressed, this, &LoanPage::onBorrow);
    connect(returnBtn, &QPushButton::clicked, this, &LoanPage::onReturn);
}

void LoanPage::refresh()
{
    m_loans = m_service.activeLoans(500);
    m_table->setRowCount(m_loans.size());
    for (int row = 0; row < m_loans.size(); ++row) {
        const lib::Loan &l = m_loans.at(row);
        const QStringList cells = {
            QString::number(l.id), l.readerNo, l.readerName, l.isbn,
            l.bookTitle, l.borrowAt, l.dueAt};
        for (int col = 0; col < cells.size(); ++col)
            m_table->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
    m_summary->setText(QStringLiteral("当前在借 %1 条").arg(m_loans.size()));
}

void LoanPage::onBorrow()
{
    const QString readerNo = m_readerNo->text().trimmed();
    const QString isbn     = m_isbn->text().trimmed();
    if (readerNo.isEmpty() || isbn.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请填写读者证号与图书 ISBN"));
        return;
    }

    lib::Reader reader;
    if (!m_service.findReaderByNo(readerNo, &reader)) {
        QMessageBox::warning(this, QStringLiteral("借阅失败"),
                             QStringLiteral("未找到读者证号：%1").arg(readerNo));
        return;
    }

    // 界面只负责解析 ISBN → 图书主键，库存与资格校验全部在业务层事务内完成
    lib::Book book;
    if (!m_service.findBookByIsbn(isbn, &book)) {
        QMessageBox::warning(this, QStringLiteral("借阅失败"),
                             QStringLiteral("未找到 ISBN 为 %1 的图书").arg(isbn));
        return;
    }

    showResult(m_service.borrowBook(book.id, reader.id, m_days->value()));
    refresh();
}

void LoanPage::onReturn()
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在清单中选择一条借阅记录"));
        return;
    }
    const qint64 loanId = m_table->item(items.first()->row(), 0)->text().toLongLong();
    showResult(m_service.returnLoan(loanId));
    refresh();
}

void LoanPage::showResult(const lib::OperationResult &result)
{
    if (result.ok)
        QMessageBox::information(this, QStringLiteral("成功"), result.message);
    else
        QMessageBox::warning(this, QStringLiteral("操作失败"), result.message);
}
