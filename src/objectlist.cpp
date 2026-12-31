#include "objectlist.h"

#include <QHeaderView>
#include <QItemSelectionModel>
#include <QScopedValueRollback>
#include <QTreeView>

#include <algorithm>

bool ObjectListModel::Object::operator==(const Object& other) const
{
  return id == other.id && class_name == other.class_name && color == other.color &&
         points == other.points && area == other.area && visible == other.visible;
}

void ObjectListModel::SetObjects(const QVector<Object>& objects)
{
  const bool same_rows =
      std::equal(objects.begin(), objects.end(), objects_.begin(), objects_.end(),
                 [](const Object& a, const Object& b) { return a.id == b.id; });
  if (!same_rows)
  {
    beginResetModel();
    objects_ = objects;
    endResetModel();
    return;
  }
  for (int row = 0; row < objects.size(); ++row)
  {
    if (objects_[row] == objects[row])
      continue;
    objects_[row] = objects[row];
    emit dataChanged(index(row, 0), index(row, kColumnCount - 1));
  }
}

int ObjectListModel::HiddenCount() const
{
  return static_cast<int>(std::count_if(objects_.begin(), objects_.end(),
                                        [](const Object& object) { return !object.visible; }));
}

int ObjectListModel::RowOf(segcore::SegmentId id) const
{
  const auto it = std::find_if(objects_.begin(), objects_.end(),
                               [id](const Object& object) { return object.id == id; });
  return it != objects_.end() ? static_cast<int>(it - objects_.begin()) : -1;
}

int ObjectListModel::rowCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : static_cast<int>(objects_.size());
}

int ObjectListModel::columnCount(const QModelIndex& parent) const
{
  return parent.isValid() ? 0 : kColumnCount;
}

QVariant ObjectListModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() >= objects_.size())
    return {};
  const Object& object = objects_[index.row()];
  if (role == Qt::TextAlignmentRole && index.column() != kClassColumn)
    return QVariant(Qt::AlignRight | Qt::AlignVCenter);
  if (index.column() == kClassColumn)
  {
    if (role == Qt::DecorationRole)
      return object.color;
    if (role == Qt::CheckStateRole)
      return object.visible ? Qt::Checked : Qt::Unchecked;
    if (role == Qt::ToolTipRole)
      return QStringLiteral("Clear the check box to hide this object on the screen");
  }
  if (role != Qt::DisplayRole)
    return {};
  switch (index.column())
  {
    case kClassColumn:
      return QStringLiteral("%1  %2").arg(index.row() + 1).arg(object.class_name);
    case kPointsColumn:
      return object.points;
    case kAreaColumn:
      return QString::number(object.area, 'f', 0);
    default:
      return {};
  }
}

bool ObjectListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
  if (!index.isValid() || index.column() != kClassColumn || role != Qt::CheckStateRole)
    return false;
  emit VisibilityEdited(objects_[index.row()].id, value.toInt() == Qt::Checked);
  return true;
}

QVariant ObjectListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
  if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
    return {};
  switch (section)
  {
    case kClassColumn:
      return QStringLiteral("Object");
    case kPointsColumn:
      return QStringLiteral("Points");
    case kAreaColumn:
      return QStringLiteral("Area (px)");
    default:
      return {};
  }
}

Qt::ItemFlags ObjectListModel::flags(const QModelIndex& index) const
{
  Qt::ItemFlags flags = QAbstractTableModel::flags(index);
  if (index.isValid() && index.column() == kClassColumn)
    flags |= Qt::ItemIsUserCheckable;
  return flags;
}

ObjectListDock::ObjectListDock(ObjectListModel* model, QWidget* parent)
    : QDockWidget(QStringLiteral("Objects"), parent), model_(model), view_(new QTreeView(this))
{
  setObjectName(QStringLiteral("objectListDock"));
  view_->setObjectName(QStringLiteral("objectListView"));
  view_->setModel(model_);
  view_->setRootIsDecorated(false);
  view_->setUniformRowHeights(true);
  view_->setSelectionMode(QAbstractItemView::SingleSelection);
  view_->setContextMenuPolicy(Qt::ActionsContextMenu);
  view_->header()->setStretchLastSection(false);
  view_->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
  view_->header()->setSectionResizeMode(ObjectListModel::kClassColumn, QHeaderView::Stretch);
  setWidget(view_);

  connect(view_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
          [this](const QModelIndex& current)
          {
            if (!updating_ && current.isValid())
              emit ObjectActivated(model_->Objects()[current.row()].id);
          });
  // A click on the row that is current already, e.g. after Esc deselected its polygon
  connect(view_, &QTreeView::clicked, this, [this](const QModelIndex& index)
          { emit ObjectActivated(model_->Objects()[index.row()].id); });
}

void ObjectListDock::SetSelectedObject(segcore::SegmentId id)
{
  const QScopedValueRollback<bool> guard(updating_, true);
  const int row = model_->RowOf(id);
  if (row < 0)
  {
    view_->selectionModel()->clear();
    return;
  }
  if (view_->currentIndex().row() == row && view_->selectionModel()->hasSelection())
    return;
  const QModelIndex index = model_->index(row, 0);
  view_->setCurrentIndex(index);
  view_->scrollTo(index);
}
