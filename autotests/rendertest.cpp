/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/sheet.h"
#include "core/workbook.h"
#include "gui/document.h"
#include "gui/mainwindow.h"
#include "gui/sheetview.h"

#include <KLocalizedString>

#include <QAbstractItemModel>
#include <QApplication>
#include <QImage>
#include <QScreen>
#include <QStandardPaths>
#include <QTest>

/**
 * Partial repaints (hovering, single-cell updates) must leave exactly the
 * pixels a full repaint does. Gridlines and borders straddle cell edges, so a
 * cell repainted on its own must not wipe what its neighbours drew there.
 * CMake runs this at 100 % and at a fractional scale factor.
 */
class RenderTest : public QObject
{
    Q_OBJECT

private:
    MainWindow *m_window = nullptr;
    SheetView *m_view = nullptr;

    // What is actually on screen: the backing store, not a fresh render.
    QImage screenImage() const
    {
        QApplication::processEvents();
        const QPoint topLeft = m_view->viewport()->mapTo(m_window, QPoint(0, 0));
        const QSize size = m_view->viewport()->size();
        return m_window->screen()->grabWindow(m_window->winId(), topLeft.x(), topLeft.y(), size.width(), size.height()).toImage();
    }

    QImage fullRepaintImage() const
    {
        m_view->viewport()->repaint();
        return screenImage();
    }

    static int differingPixels(const QImage &a, const QImage &b)
    {
        if (a.size() != b.size()) {
            return -1;
        }
        int count = 0;
        for (int y = 0; y < a.height(); ++y) {
            for (int x = 0; x < a.width(); ++x) {
                count += a.pixel(x, y) != b.pixel(x, y);
            }
        }
        return count;
    }

    QPoint cellCenter(int row, int column) const
    {
        return {m_view->columnViewportPosition(column) + m_view->columnWidth(column) / 2, m_view->rowViewportPosition(row) + m_view->rowHeight(row) / 2};
    }

    void hoverEverywhere()
    {
        for (int column = 0; column < 8; ++column) {
            for (int row = 0; row < 16; ++row) {
                QTest::mouseMove(m_view->viewport(), cellCenter(row, column));
            }
        }
        for (int row = 15; row >= 0; --row) {
            for (int column = 7; column >= 0; --column) {
                QTest::mouseMove(m_view->viewport(), cellCenter(row, column));
            }
        }
    }

    void updateCellsOneByOne()
    {
        for (int row = 0; row < 16; ++row) {
            for (int column = 0; column < 8; ++column) {
                m_view->update(m_view->model()->index(row, column));
                QApplication::processEvents();
            }
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        KLocalizedString::setApplicationDomain("kolumn");
        m_window = new MainWindow;
        m_window->newDocument();
        m_window->resize(1000, 700);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_view = m_window->findChild<SheetView *>();
        QVERIFY(m_view);
        QVERIFY(!fullRepaintImage().isNull());
    }

    void hoverKeepsGridlines()
    {
        const QImage before = fullRepaintImage();
        hoverEverywhere();
        QCOMPARE(differingPixels(screenImage(), before), 0);
    }

    void cellUpdatesKeepGridlines()
    {
        // Data changes, closing an editor, recalculation: all repaint single cells.
        const QImage before = fullRepaintImage();
        updateCellsOneByOne();
        QCOMPARE(differingPixels(screenImage(), before), 0);
    }

    void cellUpdatesKeepBordersAndFills()
    {
        // Thick borders reach furthest into the neighbouring cells.
        Workbook *wb = m_window->document()->workbook();
        Sheet *sheet = wb->sheet(0);
        CellFormat boxed;
        const CellBorder thick{CellBorder::Style::Thick, QColor()};
        boxed.leftBorder = boxed.rightBorder = boxed.topBorder = boxed.bottomBorder = thick;
        CellFormat filled = boxed;
        filled.fillColor = QColor(0xC6EFCE);
        for (int row = 2; row < 9; ++row) {
            for (int column = 1; column < 5; ++column) {
                Cell cell;
                cell.value = Value::text(QStringLiteral("x"));
                cell.styleId = wb->internFormat((row + column) % 2 ? boxed : filled);
                sheet->setCell(row, column, cell);
            }
        }
        const QImage before = fullRepaintImage();
        updateCellsOneByOne();
        hoverEverywhere();
        QCOMPARE(differingPixels(screenImage(), before), 0);
    }

    void cleanupTestCase()
    {
        delete m_window;
    }
};

QTEST_MAIN(RenderTest)

#include "rendertest.moc"
