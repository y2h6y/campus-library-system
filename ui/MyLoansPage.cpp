#include "MyLoansPage.h"

#include "library/LibraryService.h"

#include <QDateTime>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

MyLoansPage::MyLoansPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    m_header = new QLabel(this);
    m_header->setTextFormat(Qt::RichText);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({QStringLiteral("题名"), QStringLiteral("ISBN"),
                                        QStringLiteral("借出时间"), QStringLiteral("应还时间"),
                                        QStringLiteral("归还时间"), QStringLiteral("状态")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);

    m_info = new QLabel(this);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_header);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_info);
}

void MyLoansPage::refresh()
{
    const lib::User &user = m_service.currentUser();
    m_header->setText(QStringLiteral("<b>%1</b>（读者证号 %2）的借阅记录")
                          .arg(user.displayName.toHtmlEscaped(), user.username.toHtmlEscaped()));

    const QVector<lib::Loan> loans = m_service.readerLoans(user.readerId, 500);
    const QString now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    int active = 0, overdue = 0;

    m_table->setRowCount(loans.size());
    for (int row = 0; row < loans.size(); ++row) {
        const lib::Loan &l = loans.at(row);
        const bool isOverdue = l.active() && l.dueAt < now;
        if (l.active())
            ++active;
        if (isOverdue)
            ++overdue;
        const QString status = isOverdue ? QStringLiteral("已逾期")
                              : l.active() ? QStringLiteral("在借") : QStringLiteral("已归还");
        const QStringList cells = {l.bookTitle, l.isbn, l.borrowAt, l.dueAt,
                                   l.returnAt.isEmpty() ? QStringLiteral("—") : l.returnAt, status};
        for (int col = 0; col < cells.size(); ++col) {
            auto *item = new QTableWidgetItem(cells.at(col));
            if (isOverdue)
                item->setForeground(QColor(0xc0, 0x39, 0x2b));
            m_table->setItem(row, col, item);
        }
    }
    m_info->setText(overdue > 0
        ? QStringLiteral("共 %1 条记录，当前在借 %2 本，其中 <b style='color:#c0392b'>%3 本已逾期，请尽快归还</b>")
              .arg(loans.size()).arg(active).arg(overdue)
        : QStringLiteral("共 %1 条记录，当前在借 %2 本").arg(loans.size()).arg(active));
}
