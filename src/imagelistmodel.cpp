#include "imagelistmodel.h"

#include <QColor>
#include <QFileInfo>

#include "labelstore.h"

ImageState ImageStateFromLabels(const LabelStore& labels, const QString& image)
{
  switch (labels.GetLabelState(image))
  {
    case LabelStore::LabelState::kAnnotated:
      return ImageState::kAnnotated;
    case LabelStore::LabelState::kReviewedEmpty:
      return ImageState::kReviewedEmpty;
    case LabelStore::LabelState::kUntouched:
      break;
  }
  return labels.HasMeta(image) ? ImageState::kPendingReview : ImageState::kUntouched;
}

QString ImageStateName(ImageState state)
{
  switch (state)
  {
    case ImageState::kUntouched:
      return QStringLiteral("Untouched");
    case ImageState::kPendingReview:
      return QStringLiteral("AI detections to review");
    case ImageState::kReviewedEmpty:
      return QStringLiteral("Reviewed, no objects");
    case ImageState::kAnnotated:
      return QStringLiteral("Annotated");
    case ImageState::kUnreadable:
      return QStringLiteral("Cannot be read");
  }
  return {};
}

namespace
{

QColor StateColor(ImageState state)
{
  switch (state)
  {
    case ImageState::kUntouched:
      return QColor(160, 160, 160);
    case ImageState::kPendingReview:
      return QColor(230, 150, 0);
    case ImageState::kReviewedEmpty:
      return QColor(70, 140, 220);
    case ImageState::kAnnotated:
      return QColor(50, 170, 70);
    case ImageState::kUnreadable:
      return QColor(210, 40, 40);
  }
  return {};
}

}  // namespace

ImageListModel::ImageListModel(StateFunction state_of, QObject* parent)
    : QAbstractListModel(parent), state_of_(std::move(state_of))
{
}

void ImageListModel::SetImages(const QStringList& images)
{
  beginResetModel();
  images_ = images;
  states_.clear();
  states_.reserve(images_.size());
  row_of_.clear();
  row_of_.reserve(images_.size());
  for (int row = 0; row < images_.size(); ++row)
  {
    states_.append(state_of_(images_[row]));
    row_of_.insert(images_[row], row);
  }
  endResetModel();
}

void ImageListModel::RefreshImage(const QString& image)
{
  const int row = RowOf(image);
  if (row < 0)
    return;
  const ImageState state = state_of_(images_[row]);
  if (state == states_[row])
    return;
  states_[row] = state;
  emit dataChanged(index(row), index(row));
}

void ImageListModel::RefreshAll()
{
  for (int row = 0; row < images_.size(); ++row)
  {
    const ImageState state = state_of_(images_[row]);
    if (state == states_[row])
      continue;
    states_[row] = state;
    emit dataChanged(index(row), index(row));
  }
}

int ImageListModel::RowOf(const QString& image) const
{
  return row_of_.value(QFileInfo(image).fileName(), -1);
}

int ImageListModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : static_cast<int>(images_.size());
}

QVariant ImageListModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= images_.size())
    return {};
  const int row = index.row();
  switch (role)
  {
    case Qt::DisplayRole:
      return QStringLiteral("%1  %2").arg(row + 1).arg(images_[row]);
    case Qt::DecorationRole:
      return StateColor(states_[row]);
    case Qt::ToolTipRole:
      return images_[row] + " - " + ImageStateName(states_[row]);
    case kStateRole:
      return static_cast<int>(states_[row]);
    case kNameRole:
      return images_[row];
    default:
      return {};
  }
}

ImageListFilterModel::ImageListFilterModel(QObject* parent) : QSortFilterProxyModel(parent) {}

void ImageListFilterModel::SetStateFilter(std::optional<ImageState> state)
{
  if (state == state_filter_)
    return;
  state_filter_ = state;
  // invalidate(), not invalidateFilter(): the latter signals every hidden or shown block of
  // rows on its own, and interleaved states make thousands of blocks in a large project
  // (0.75 s per filter change with 10 000 images); invalidate() is one layout change.
  invalidate();
}

void ImageListFilterModel::SetNameFilter(const QString& text)
{
  if (text == name_filter_)
    return;
  name_filter_ = text;
  invalidate();  // see SetStateFilter
}

bool ImageListFilterModel::filterAcceptsRow(int source_row, const QModelIndex& source_parent) const
{
  const QModelIndex index = sourceModel()->index(source_row, 0, source_parent);
  if (state_filter_.has_value() &&
      index.data(ImageListModel::kStateRole).toInt() != static_cast<int>(*state_filter_))
  {
    return false;
  }
  return name_filter_.isEmpty() || index.data(ImageListModel::kNameRole)
                                       .toString()
                                       .contains(name_filter_, Qt::CaseInsensitive);
}
