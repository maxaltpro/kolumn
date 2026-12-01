/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FORMATCELLSDIALOG_H
#define FORMATCELLSDIALOG_H

#include "core/cellformat.h"
#include "core/value.h"

#include <KPageDialog>

class KColorButton;
class KFontChooser;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;

/**
 * Format Cells (Ctrl+1) with Microsoft Excel's tabs: Number, Alignment, Font, Border,
 * Fill and Protection.
 */
class FormatCellsDialog : public KPageDialog
{
    Q_OBJECT

public:
    enum class Page {
        Number,
        Alignment,
        Font,
        Border,
        Fill,
        Protection,
    };

    /// Border edits refer to the outline and inside lines of the selection.
    struct BorderEdits {
        bool changed = false;
        bool top = false;
        bool bottom = false;
        bool left = false;
        bool right = false;
        bool insideHorizontal = false;
        bool insideVertical = false;
        CellBorder line;
    };

    FormatCellsDialog(const CellFormat &format, const Value &sample, const QFont &defaultFont, bool date1904, QWidget *parent = nullptr);

    void setCurrentPage(Page page);
    CellFormat format() const;
    BorderEdits borderEdits() const;
    bool mergeRequested() const;

    /// Applies the fields that differ between @p before and @p after to @p target.
    static void applyChanges(CellFormat &target, const CellFormat &before, const CellFormat &after);

private:
    QWidget *createNumberPage();
    QWidget *createAlignmentPage();
    QWidget *createFontPage();
    QWidget *createBorderPage();
    QWidget *createFillPage();
    QWidget *createProtectionPage();
    void updateNumberOptions();
    void updateSample();
    QString currentNumberCode() const;

    CellFormat m_initial;
    Value m_sample;
    QFont m_defaultFont;
    bool m_date1904;
    QList<KPageWidgetItem *> m_pages;

    // Number
    QListWidget *m_categories = nullptr;
    QSpinBox *m_decimals = nullptr;
    QCheckBox *m_thousands = nullptr;
    QListWidget *m_typeList = nullptr;
    QLineEdit *m_customCode = nullptr;
    QLabel *m_sampleLabel = nullptr;

    // Alignment
    QComboBox *m_horizontal = nullptr;
    QComboBox *m_vertical = nullptr;
    QSpinBox *m_indent = nullptr;
    QSpinBox *m_rotation = nullptr;
    QCheckBox *m_wrap = nullptr;
    QCheckBox *m_shrink = nullptr;
    QCheckBox *m_merge = nullptr;

    // Font
    KFontChooser *m_fontChooser = nullptr;
    QComboBox *m_underline = nullptr;
    KColorButton *m_fontColor = nullptr;
    QCheckBox *m_automaticColor = nullptr;
    QCheckBox *m_strike = nullptr;

    // Border
    QCheckBox *m_borderTop = nullptr;
    QCheckBox *m_borderBottom = nullptr;
    QCheckBox *m_borderLeft = nullptr;
    QCheckBox *m_borderRight = nullptr;
    QCheckBox *m_borderInsideH = nullptr;
    QCheckBox *m_borderInsideV = nullptr;
    QComboBox *m_borderStyle = nullptr;
    KColorButton *m_borderColor = nullptr;
    bool m_bordersTouched = false;

    // Fill
    QCheckBox *m_noFill = nullptr;
    KColorButton *m_fillColor = nullptr;

    // Protection
    QCheckBox *m_locked = nullptr;
    QCheckBox *m_hidden = nullptr;
};

#endif // FORMATCELLSDIALOG_H
