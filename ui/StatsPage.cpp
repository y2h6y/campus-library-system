#include "StatsPage.h"

#include "library/LibraryService.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

StatsPage::StatsPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    m_overview = new QLabel(this);
    m_overview->setTextFormat(Qt::RichText);
    m_overview->setWordWrap(true);

    auto *refreshBtn = new QPushButton(QStringLiteral("刷新统计"), this);

    auto *head = new QHBoxLayout;
    head->addWidget(m_overview, 1);
    head->addWidget(refreshBtn, 0, Qt::AlignTop);

    auto *catBox = new QGroupBox(QStringLiteral("分类分布"), this);
    m_category = new QTableWidget(this);
    m_category->setColumnCount(2);
    m_category->setHorizontalHeaderLabels({QStringLiteral("分类"), QStringLiteral("种数")});
    m_category->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_category->verticalHeader()->setVisible(false);
    m_category->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *catLayout = new QVBoxLayout(catBox);
    catLayout->addWidget(m_category);

    auto *topBox = new QGroupBox(QStringLiteral("借阅热门图书"), this);
    m_topBooks = new QTableWidget(this);
    m_topBooks->setColumnCount(2);
    m_topBooks->setHorizontalHeaderLabels({QStringLiteral("题名"), QStringLiteral("借阅次数")});
    m_topBooks->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_topBooks->verticalHeader()->setVisible(false);
    m_topBooks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *topLayout = new QVBoxLayout(topBox);
    topLayout->addWidget(m_topBooks);

    auto *overdueBox = new QGroupBox(QStringLiteral("逾期记录"), this);
    m_overdue = new QTableWidget(this);
    m_overdue->setColumnCount(5);
    m_overdue->setHorizontalHeaderLabels({QStringLiteral("读者证号"), QStringLiteral("读者"),
                                          QStringLiteral("题名"), QStringLiteral("借出时间"),
                                          QStringLiteral("应还时间")});
    m_overdue->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_overdue->verticalHeader()->setVisible(false);
    m_overdue->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto *overdueLayout = new QVBoxLayout(overdueBox);
    overdueLayout->addWidget(m_overdue);

    auto *mid = new QHBoxLayout;
    mid->addWidget(catBox, 1);
    mid->addWidget(topBox, 2);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(head);
    layout->addLayout(mid, 2);
    layout->addWidget(overdueBox, 3);

    connect(refreshBtn, &QPushButton::clicked, this, &StatsPage::onRefresh);
}

void StatsPage::refresh()
{
    onRefresh();
}

void StatsPage::onRefresh()
{
    const lib::StatsSnapshot s = m_service.stats();
    m_overview->setText(QStringLiteral(
        "<b>馆藏概况</b><br/>"
        "图书种数：%1　馆藏总册数：%2　当前可借册数：%3<br/>"
        "读者人数：%4（冻结 %5）<br/>"
        "在借记录：%6　累计归还：%7　<b>逾期：%8</b>")
        .arg(s.totalBookTitles)
        .arg(s.totalCopies)
        .arg(s.availableCopies)
        .arg(s.totalReaders)
        .arg(s.frozenReaders)
        .arg(s.activeLoans)
        .arg(s.returnedLoans)
        .arg(s.overdueLoans));

    const auto cats = m_service.categoryDistribution(10);
    m_category->setRowCount(cats.size());
    for (int row = 0; row < cats.size(); ++row) {
        m_category->setItem(row, 0, new QTableWidgetItem(cats.at(row).first));
        m_category->setItem(row, 1, new QTableWidgetItem(QString::number(cats.at(row).second)));
    }

    const auto top = m_service.topBorrowedBooks(10);
    m_topBooks->setRowCount(top.size());
    for (int row = 0; row < top.size(); ++row) {
        m_topBooks->setItem(row, 0, new QTableWidgetItem(top.at(row).first));
        m_topBooks->setItem(row, 1, new QTableWidgetItem(QString::number(top.at(row).second)));
    }

    const QVector<lib::Loan> overdue = m_service.overdueLoans(500);
    m_overdue->setRowCount(overdue.size());
    for (int row = 0; row < overdue.size(); ++row) {
        const lib::Loan &l = overdue.at(row);
        m_overdue->setItem(row, 0, new QTableWidgetItem(l.readerNo));
        m_overdue->setItem(row, 1, new QTableWidgetItem(l.readerName));
        m_overdue->setItem(row, 2, new QTableWidgetItem(l.bookTitle));
        m_overdue->setItem(row, 3, new QTableWidgetItem(l.borrowAt));
        m_overdue->setItem(row, 4, new QTableWidgetItem(l.dueAt));
    }
}
