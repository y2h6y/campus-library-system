#include "QueryPage.h"

#include "library/LibraryService.h"

#include <QCheckBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

QueryPage::QueryPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    // ---- 图书条件查询 ----
    auto *bookBox = new QGroupBox(QStringLiteral("图书条件查询"), this);
    m_title    = new QLineEdit(this);
    m_author   = new QLineEdit(this);
    m_category = new QLineEdit(this);
    m_isbn     = new QLineEdit(this);
    m_title->setPlaceholderText(QStringLiteral("题名包含…"));
    m_author->setPlaceholderText(QStringLiteral("作者"));
    m_category->setPlaceholderText(QStringLiteral("分类"));
    m_isbn->setPlaceholderText(QStringLiteral("ISBN"));
    m_available = new QCheckBox(QStringLiteral("仅可借"), this);

    auto *searchBtn = new QPushButton(QStringLiteral("查询"), this);

    auto *form = new QHBoxLayout;
    form->addWidget(new QLabel(QStringLiteral("题名："), this));
    form->addWidget(m_title, 2);
    form->addWidget(new QLabel(QStringLiteral("作者："), this));
    form->addWidget(m_author, 1);
    form->addWidget(new QLabel(QStringLiteral("分类："), this));
    form->addWidget(m_category, 1);
    form->addWidget(new QLabel(QStringLiteral("ISBN："), this));
    form->addWidget(m_isbn, 1);
    form->addWidget(m_available);
    form->addWidget(searchBtn);

    m_bookTable = new QTableWidget(this);
    m_bookTable->setColumnCount(7);
    m_bookTable->setHorizontalHeaderLabels({QStringLiteral("ISBN"), QStringLiteral("题名"),
                                            QStringLiteral("作者"), QStringLiteral("出版社"),
                                            QStringLiteral("分类"), QStringLiteral("总册数"),
                                            QStringLiteral("可借")});
    m_bookTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_bookTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_bookTable->setAlternatingRowColors(true);
    m_bookTable->verticalHeader()->setVisible(false);
    m_bookTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);

    m_bookInfo = new QLabel(this);

    auto *bookLayout = new QVBoxLayout(bookBox);
    bookLayout->addLayout(form);
    bookLayout->addWidget(m_bookTable, 1);
    bookLayout->addWidget(m_bookInfo);

    // ---- 读者借阅记录 ----
    auto *loanBox = new QGroupBox(QStringLiteral("读者借阅记录检索"), this);
    m_readerNo = new QLineEdit(this);
    m_readerNo->setPlaceholderText(QStringLiteral("输入读者证号"));
    auto *readerBtn = new QPushButton(QStringLiteral("查询记录"), this);

    auto *readerRow = new QHBoxLayout;
    readerRow->addWidget(new QLabel(QStringLiteral("读者证号："), this));
    readerRow->addWidget(m_readerNo, 1);
    readerRow->addWidget(readerBtn);

    m_loanTable = new QTableWidget(this);
    m_loanTable->setColumnCount(6);
    m_loanTable->setHorizontalHeaderLabels({QStringLiteral("题名"), QStringLiteral("ISBN"),
                                            QStringLiteral("借出时间"), QStringLiteral("应还时间"),
                                            QStringLiteral("归还时间"), QStringLiteral("状态")});
    m_loanTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_loanTable->setAlternatingRowColors(true);
    m_loanTable->verticalHeader()->setVisible(false);
    m_loanTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);

    m_loanInfo = new QLabel(this);

    auto *loanLayout = new QVBoxLayout(loanBox);
    loanLayout->addLayout(readerRow);
    loanLayout->addWidget(m_loanTable, 1);
    loanLayout->addWidget(m_loanInfo);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(bookBox, 3);
    layout->addWidget(loanBox, 2);

    connect(searchBtn, &QPushButton::clicked, this, &QueryPage::onSearchBooks);
    connect(m_title, &QLineEdit::returnPressed, this, &QueryPage::onSearchBooks);
    connect(m_isbn, &QLineEdit::returnPressed, this, &QueryPage::onSearchBooks);
    connect(readerBtn, &QPushButton::clicked, this, &QueryPage::onSearchReader);
    connect(m_readerNo, &QLineEdit::returnPressed, this, &QueryPage::onSearchReader);
}

void QueryPage::refresh()
{
    // 查询页不主动刷新，保留用户当前的查询条件与结果
}

void QueryPage::onSearchBooks()
{
    // 题名、作者、分类各为一个包含式条件；这里按“题名或作者或 ISBN”组织关键字，
    // 分类作为等值过滤，避免把多个包含条件串成难以利用索引的复杂 LIKE。
    lib::BookFilter filter;
    filter.keyword = m_title->text().trimmed();
    if (filter.keyword.isEmpty())
        filter.keyword = m_isbn->text().trimmed();
    if (filter.keyword.isEmpty())
        filter.keyword = m_author->text().trimmed();
    filter.category      = m_category->text().trimmed();
    filter.onlyAvailable = m_available->isChecked();
    filter.limit         = 500;

    qint64 total = 0;
    const QVector<lib::Book> books = m_service.searchBooks(filter, &total);

    m_bookTable->setRowCount(books.size());
    for (int row = 0; row < books.size(); ++row) {
        const lib::Book &b = books.at(row);
        const QStringList cells = {b.isbn, b.title, b.author, b.publisher, b.category,
                                   QString::number(b.totalCopies), QString::number(b.availableCopies)};
        for (int col = 0; col < cells.size(); ++col)
            m_bookTable->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
    m_bookInfo->setText(QStringLiteral("命中 %1 条，显示 %2 条").arg(total).arg(books.size()));
}

void QueryPage::onSearchReader()
{
    const QString readerNo = m_readerNo->text().trimmed();
    m_loanTable->setRowCount(0);
    if (readerNo.isEmpty()) {
        m_loanInfo->setText(QStringLiteral("请输入读者证号"));
        return;
    }

    lib::Reader reader;
    if (!m_service.findReaderByNo(readerNo, &reader)) {
        m_loanInfo->setText(QStringLiteral("未找到读者：%1").arg(readerNo));
        return;
    }

    const QVector<lib::Loan> loans = m_service.readerLoans(reader.id, 500);
    m_loanTable->setRowCount(loans.size());
    for (int row = 0; row < loans.size(); ++row) {
        const lib::Loan &l = loans.at(row);
        const QStringList cells = {l.bookTitle, l.isbn, l.borrowAt, l.dueAt,
                                   l.returnAt.isEmpty() ? QStringLiteral("—") : l.returnAt,
                                   l.active() ? QStringLiteral("在借") : QStringLiteral("已归还")};
        for (int col = 0; col < cells.size(); ++col)
            m_loanTable->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
    m_loanInfo->setText(QStringLiteral("%1（%2）共 %3 条借阅记录")
                            .arg(reader.name, reader.readerNo)
                            .arg(loans.size()));
}
