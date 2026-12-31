#ifndef OBJECTLIST_H
#define OBJECTLIST_H

#include <segcore/types.h>

#include <QAbstractTableModel>
#include <QColor>
#include <QDockWidget>
#include <QString>
#include <QVector>

class QTreeView;

// The polygons of the shown image for the object list. It holds a copy given by SetObjects();
// edits of the check boxes are only reported (VisibilityEdited), the owner applies them and
// calls SetObjects() again.
class ObjectListModel : public QAbstractTableModel
{
  Q_OBJECT

 public:
  enum Column
  {
    kClassColumn,  // check box (shown or hidden), color and class name
    kPointsColumn,
    kAreaColumn,
    kColumnCount
  };

  struct Object
  {
    segcore::SegmentId id = segcore::kInvalidSegmentId;
    QString class_name;
    QColor color;
    int points = 0;
    double area = 0.0;  // image pixels
    bool visible = true;

    bool operator==(const Object& other) const;
  };

  using QAbstractTableModel::QAbstractTableModel;

  // Keeps the rows (and so the selection and scroll position of a view) when the ids and
  // their order did not change; otherwise resets the model.
  void SetObjects(const QVector<Object>& objects);
  const QVector<Object>& Objects() const { return objects_; }
  int HiddenCount() const;
  int RowOf(segcore::SegmentId id) const;  // -1 if there is none

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  int columnCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;

 signals:
  void VisibilityEdited(segcore::SegmentId id, bool visible);

 private:
  QVector<Object> objects_;
};

// Dockable list of the objects in the shown image. It shows `model` (owned by the caller) and
// reports the row the user chose; the caller selects the polygon on the canvas.
class ObjectListDock : public QDockWidget
{
  Q_OBJECT

 public:
  explicit ObjectListDock(ObjectListModel* model, QWidget* parent = nullptr);

  // Marks the row of `id` without reporting it; kInvalidSegmentId clears the mark.
  void SetSelectedObject(segcore::SegmentId id);
  QTreeView* View() const { return view_; }

 signals:
  void ObjectActivated(segcore::SegmentId id);

 private:
  ObjectListModel* model_;
  QTreeView* view_;
  bool updating_ = false;  // SetSelectedObject is running
};

#endif  // OBJECTLIST_H
