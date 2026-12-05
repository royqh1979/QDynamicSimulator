#pragma once

#include <core/Document.h>

#include <QDialog>
#include <QPointer>

class DocumentController;
class EquationEditor;
class QDialogButtonBox;
class QDoubleSpinBox;
class NumericSpinBox;
class QTabWidget;
class QFontComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;

class FormulaEditorDialog : public QDialog
{
    Q_OBJECT

public:
    FormulaEditorDialog(DocumentController *controller, qds::core::EntityId id, QWidget *parent = nullptr);
    void setReadOnly(bool readOnly);
    void accept() override;

private:
    QPointer<DocumentController> m_controller;
    qds::core::EntityId m_id;
    qds::core::ElementKind m_kind = qds::core::ElementKind::Variable;
    QLineEdit *m_nameEdit;
    EquationEditor *m_equationEdit;
    QLineEdit *m_flowsEdit;
    QLineEdit *m_unitEdit;
    QLineEdit *m_commentEdit;
    QDialogButtonBox *m_buttons;
    QTabWidget *m_tabs;
    NumericSpinBox *m_minimum;
    NumericSpinBox *m_maximum;
    NumericSpinBox *m_step;
    bool m_readOnly = false;
};

class DisplayPropertiesDialog : public QDialog
{
    Q_OBJECT

public:
    DisplayPropertiesDialog(DocumentController *controller, qds::core::EntityId id, QWidget *parent = nullptr);
    void accept() override;

private:
    QPointer<DocumentController> m_controller;
    qds::core::EntityId m_id;
    qds::core::ElementKind m_kind = qds::core::ElementKind::Variable;
    QDoubleSpinBox *m_xPosition;
    QDoubleSpinBox *m_yPosition;
    QFontComboBox *m_fontCombo;
    QSpinBox *m_fontSize;
    QLineEdit *m_commentEdit;
};
