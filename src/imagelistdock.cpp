#include "imagelistdock.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QVBoxLayout>

#include "imagelistmodel.h"

ImageListDock::ImageListDock(ImageListModel* model, QWidget* parent)
    : QDockWidget(QStringLiteral("Images"), parent),
      model_(model),
      filter_model_(new ImageListFilterModel(this))
{
  setObjectName(QStringLiteral("imageListDock"));
  filter_model_->setSourceModel(model_);

  auto* content = new QWidget(this);
  auto* layout = new QVBoxLayout(content);
  layout->setContentsMargins(4, 4, 4, 4);

  auto* filters = new QHBoxLayout();
  name_filter_ = new QLineEdit(content);
  name_filter_->setObjectName(QStringLiteral("imageNameFilter"));
  name_filter_->setPlaceholderText(QStringLiteral("Filter by name"));
  name_filter_->setClearButtonEnabled(true);
  filters->addWidget(name_filter_, 1);

  state_filter_ = new QComboBox(content);
  state_filter_->setObjectName(QStringLiteral("imageStateFilter"));
  state_filter_->addItem(QStringLiteral("All states"));
  for (ImageState state : {ImageState::kUntouched, ImageState::kPendingReview,
                           ImageState::kReviewedEmpty, ImageState::kAnnotated})
  {
    state_filter_->addItem(ImageStateName(state), static_cast<int>(state));
  }
  filters->addWidget(state_filter_);
  layout->addLayout(filters);

  view_ = new QListView(content);
  view_->setObjectName(QStringLiteral("imageListView"));
  view_->setModel(filter_model_);
  // Uniform rows let the view lay out 10 000 images without asking each one for its size.
  view_->setUniformItemSizes(true);
  view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  view_->setSelectionMode(QAbstractItemView::SingleSelection);
  layout->addWidget(view_, 1);

  count_label_ = new QLabel(content);
  count_label_->setObjectName(QStringLiteral("imageCountLabel"));
  layout->addWidget(count_label_);
  setWidget(content);

  connect(name_filter_, &QLineEdit::textChanged, filter_model_,
          &ImageListFilterModel::SetNameFilter);
  connect(state_filter_, &QComboBox::currentIndexChanged, this,
          &ImageListDock::OnStateFilterChanged);
  connect(view_, &QListView::clicked, this, &ImageListDock::OnViewActivated);
  connect(view_, &QListView::activated, this, &ImageListDock::OnViewActivated);
  // Filter changes, rescans and state changes under a state filter all change the shown rows.
  connect(filter_model_, &QAbstractItemModel::modelReset, this, &ImageListDock::UpdateShownRows);
  connect(filter_model_, &QAbstractItemModel::layoutChanged, this,
          &ImageListDock::UpdateShownRows);
  connect(filter_model_, &QAbstractItemModel::rowsInserted, this,
          &ImageListDock::UpdateShownRows);
  connect(filter_model_, &QAbstractItemModel::rowsRemoved, this,
          &ImageListDock::UpdateShownRows);
  UpdateShownRows();
}

void ImageListDock::SetCurrentImage(int row)
{
  current_row_ = row;
  const QModelIndex proxy_index = filter_model_->mapFromSource(model_->index(row));
  if (!proxy_index.isValid())
  {
    // Filtered out or none: no row may look like the shown image
    view_->selectionModel()->clear();
    return;
  }
  view_->setCurrentIndex(proxy_index);
  view_->scrollTo(proxy_index);
}

void ImageListDock::OnStateFilterChanged(int combo_index)
{
  const QVariant state = state_filter_->itemData(combo_index);
  filter_model_->SetStateFilter(state.isValid()
                                    ? std::optional<ImageState>(ImageState(state.toInt()))
                                    : std::nullopt);
}

void ImageListDock::OnViewActivated(const QModelIndex& proxy_index)
{
  const QModelIndex source = filter_model_->mapToSource(proxy_index);
  if (source.isValid()) emit ImageActivated(source.row());
}

void ImageListDock::UpdateShownRows()
{
  const int shown = filter_model_->rowCount();
  const int total = model_->rowCount();
  count_label_->setText(shown == total ? QStringLiteral("%1 images").arg(total)
                                       : QStringLiteral("%1 of %2 images").arg(shown).arg(total));
  SetCurrentImage(current_row_);
}
