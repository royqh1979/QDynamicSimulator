#include "ElementPropertyDialogs.h"

#include "DocumentController.h"
#include "EquationEditor.h"
#include "NumericSpinBox.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <cmath>

using namespace qds::core;

FormulaEditorDialog::FormulaEditorDialog(DocumentController *controller, EntityId id, QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
    , m_id(id)
    , m_nameEdit(new QLineEdit(this))
    , m_equationEdit(new EquationEditor(this))
    , m_flowsEdit(new QLineEdit(this))
    , m_unitEdit(new QLineEdit(this))
    , m_commentEdit(new QLineEdit(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
    , m_tabs(new QTabWidget(this))
    , m_minimum(new NumericSpinBox(this))
    , m_maximum(new NumericSpinBox(this))
    , m_step(new NumericSpinBox(this))
{
    setObjectName(QStringLiteral("formulaEditorDialog"));
    m_nameEdit->setObjectName(QStringLiteral("nameEdit"));
    m_equationEdit->setObjectName(QStringLiteral("equationEdit"));
    m_flowsEdit->setObjectName(QStringLiteral("flowsEdit"));
    m_flowsEdit->setReadOnly(true);
    m_unitEdit->setObjectName(QStringLiteral("unitEdit"));
    m_commentEdit->setObjectName(QStringLiteral("commentEdit"));

    const ModelElement *model = m_controller ? dynamic_cast<const ModelElement *>(m_controller->document().find(id)) : nullptr;
    if (model)
        m_kind = model->kind();
    setWindowTitle(tr("Formula Editor"));
    const auto *stock = dynamic_cast<const Stock *>(model);
    QLabel *equationLabel = new QLabel(stock ? tr("Initial value") : tr("Equation"), this);
    equationLabel->setObjectName(QStringLiteral("equationLabel"));
    QLabel *flowsLabel = new QLabel(tr("Connected flows"), this);
    m_flowsEdit->setVisible(stock != nullptr);
    flowsLabel->setVisible(stock != nullptr);
    if (stock) {
        QStringList inflows;
        QStringList outflows;
        for (const ModelElement &entry : m_controller->document().model().elements()) {
            if (entry.kind() != ElementKind::Flow)
                continue;
            const auto &flow = static_cast<const Flow &>(entry);
            if (flow.endpoints().to == id)
                inflows.push_back(flow.displayName());
            if (flow.endpoints().from == id)
                outflows.push_back(flow.displayName());
        }
        m_flowsEdit->setText(tr("In: %1  Out: %2").arg(inflows.join(", "), outflows.join(", ")));
    }
    m_nameEdit->setText(model ? model->displayName() : QString());
    m_equationEdit->setText(stock ? stock->initialEquation() : model ? model->equation() : QString());
    m_unitEdit->setText(model ? model->unit() : QString());
    m_commentEdit->setText(model ? model->comment() : QString());
    QStringList completionWords;
    if (m_controller) {
        for (const ModelElement &entry : m_controller->document().model().elements())
            completionWords.push_back(entry.displayName());
        for (const MacroDefinition &macro : m_controller->document().macros())
            completionWords.push_back(macro.displayName());
    }
    m_equationEdit->setCompletionWords(completionWords);

    QFormLayout *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(tr("Name"), m_nameEdit);
    form->addRow(equationLabel, m_equationEdit);
    form->addRow(flowsLabel, m_flowsEdit);
    form->addRow(tr("Unit"), m_unitEdit);
    form->addRow(tr("Comment"), m_commentEdit);
    const double currentValue = model ? numericLiteralValue(model->formula()).value_or(0.0) : 0.0;
    const double span = std::max(1.0, std::abs(currentValue));
    const SimulationRange range = model && model->simulationRange() ? *model->simulationRange()
        : SimulationRange {currentValue - span, currentValue + span, span / 100.0};
    for (NumericSpinBox *spin : {m_minimum, m_maximum, m_step}) {
        spin->setDecimals(12);
        spin->setRange(-1.0e12, 1.0e12);
    }
    m_step->setRange(1.0e-9, 1.0e12);
    m_minimum->setObjectName(QStringLiteral("rangeMinimum"));
    m_maximum->setObjectName(QStringLiteral("rangeMaximum"));
    m_step->setObjectName(QStringLiteral("rangeStep"));
    m_minimum->setValue(range.minimum);
    m_maximum->setValue(range.maximum);
    m_step->setValue(range.step);

    auto *formulaPage = new QWidget(this);
    auto *formulaLayout = new QVBoxLayout(formulaPage);
    formulaLayout->addLayout(form, 1);
    m_tabs->setObjectName(QStringLiteral("formulaTabs"));
    m_tabs->addTab(formulaPage, tr("Formula"));
    auto *rangePage = new QWidget(this);
    rangePage->setObjectName(QStringLiteral("simulationRangeTab"));
    auto *rangeForm = new QFormLayout(rangePage);
    rangeForm->addRow(tr("Minimum"), m_minimum);
    rangeForm->addRow(tr("Maximum"), m_maximum);
    rangeForm->addRow(tr("Step"), m_step);
    const int rangeIndex = m_tabs->addTab(rangePage, tr("Simulation range"));
    m_tabs->setTabEnabled(rangeIndex, model && m_controller->document().isScalarLiteralVariable(m_id));

    connect(m_buttons, &QDialogButtonBox::accepted, this, &FormulaEditorDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &FormulaEditorDialog::reject);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs, 1);
    layout->addWidget(m_buttons);
}

void FormulaEditorDialog::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    m_nameEdit->setReadOnly(readOnly);
    m_equationEdit->setReadOnly(readOnly);
    m_unitEdit->setReadOnly(readOnly);
    m_commentEdit->setReadOnly(readOnly);
    m_minimum->setEnabled(!readOnly);
    m_maximum->setEnabled(!readOnly);
    m_step->setEnabled(!readOnly);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!readOnly);
}

void FormulaEditorDialog::accept()
{
    if (m_readOnly) {
        QDialog::reject();
        return;
    }
    if (!m_controller)
        return;
    const ModelElement *model = dynamic_cast<const ModelElement *>(m_controller->document().find(m_id));
    if (!model || model->kind() != m_kind)
        return;
    const QString name = m_nameEdit->text();
    const QString equation = m_equationEdit->text();
    const QString unit = m_unitEdit->text();
    const QString comment = m_commentEdit->text();
    if (!m_controller->document().canRename(m_id, name)) {
        QMessageBox::warning(this, tr("Invalid name"), tr("The name cannot be empty or duplicate another variable."));
        return;
    }
    if (m_controller->document().isScalarLiteralVariable(m_id) && m_minimum->value() > m_maximum->value()) {
        QMessageBox::warning(this, tr("Invalid range"), tr("The minimum cannot exceed the maximum."));
        return;
    }
    m_controller->undoStack().beginMacro(tr("Edit formula"));
    m_controller->renameElement(m_id, name);
    if (model->kind() == ElementKind::Stock)
        m_controller->setInitialEquation(m_id, equation);
    else
        m_controller->setEquation(m_id, equation);
    m_controller->setUnit(m_id, unit);
    m_controller->setComment(m_id, comment);
    if (m_controller->document().isScalarLiteralVariable(m_id))
        m_controller->setSimulationRange(m_id, SimulationRange {m_minimum->value(), m_maximum->value(), m_step->value()});
    m_controller->undoStack().endMacro();
    QDialog::accept();
}

DisplayPropertiesDialog::DisplayPropertiesDialog(DocumentController *controller, EntityId id, QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
    , m_id(id)
    , m_xPosition(new QDoubleSpinBox(this))
    , m_yPosition(new QDoubleSpinBox(this))
    , m_fontCombo(new QFontComboBox(this))
    , m_fontSize(new QSpinBox(this))
    , m_commentEdit(new QLineEdit(this))
{
    setObjectName(QStringLiteral("displayPropertiesDialog"));
    setWindowTitle(tr("Display Properties"));
    m_xPosition->setObjectName(QStringLiteral("xPosition"));
    m_yPosition->setObjectName(QStringLiteral("yPosition"));
    m_fontCombo->setObjectName(QStringLiteral("fontCombo"));
    m_fontSize->setObjectName(QStringLiteral("fontSize"));
    m_commentEdit->setObjectName(QStringLiteral("commentEdit"));
    for (QDoubleSpinBox *position : {m_xPosition, m_yPosition}) {
        position->setRange(-1e9, 1e9);
        position->setDecimals(3);
    }
    m_fontSize->setRange(6, 96);

    const DocumentElement *element = m_controller ? m_controller->document().find(id) : nullptr;
    if (element)
        m_kind = element->kind();
    const auto *comment = dynamic_cast<const Comment *>(element);
    if (m_controller) {
        const Vec2 position = m_controller->document().diagram().position(id);
        m_xPosition->setValue(position.x);
        m_yPosition->setValue(position.y);
    }
    QFont font = QApplication::font();
    if (m_controller) {
        const FontStyle style = m_controller->document().diagram().fontStyle(id);
        if (!style.family.isEmpty())
            font.setFamily(style.family);
        if (style.pointSize > 0)
            font.setPointSize(style.pointSize);
    }
    m_fontCombo->setCurrentFont(font);
    m_fontSize->setValue(font.pointSize());
    m_commentEdit->setText(comment ? comment->content() : QString());

    QFormLayout *form = new QFormLayout;
    form->addRow(tr("X"), m_xPosition);
    form->addRow(tr("Y"), m_yPosition);
    form->addRow(tr("Font"), m_fontCombo);
    form->addRow(tr("Size"), m_fontSize);
    QLabel *contentLabel = new QLabel(tr("Content"), this);
    contentLabel->setObjectName(QStringLiteral("contentLabel"));
    m_commentEdit->setVisible(comment != nullptr);
    contentLabel->setVisible(comment != nullptr);
    form->addRow(contentLabel, m_commentEdit);
    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &DisplayPropertiesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &DisplayPropertiesDialog::reject);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

void DisplayPropertiesDialog::accept()
{
    if (!m_controller)
        return;
    const DocumentElement *element = m_controller->document().find(m_id);
    if (!element || element->kind() != m_kind)
        return;
    const QPointF position(m_xPosition->value(), m_yPosition->value());
    QFont font = m_fontCombo->currentFont();
    font.setPointSize(m_fontSize->value());
    const QString content = m_commentEdit->text();
    m_controller->undoStack().beginMacro(tr("Edit display properties"));
    if (element->kind() == ElementKind::Comment)
        m_controller->setCommentContent(m_id, content);
    m_controller->setFontStyle(m_id, font);
    m_controller->moveElements({{m_id, position}});
    m_controller->undoStack().endMacro();
    QDialog::accept();
}
