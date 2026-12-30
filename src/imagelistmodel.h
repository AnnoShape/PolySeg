#ifndef IMAGELISTMODEL_H
#define IMAGELISTMODEL_H

#include <QAbstractListModel>
#include <QHash>
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QVector>

#include <functional>
#include <optional>

class LabelStore;

// Review state of one project image as the image list shows it (PS-906).
enum class ImageState
{
  kUntouched,      // no label file, no AI detections
  kPendingReview,  // no label file, AI detections waiting in a .meta file
  kReviewedEmpty,  // empty label file: reviewed, no objects
  kAnnotated,      // label file with polygons
  kUnreadable      // the image file cannot be read (raw data, PS-981); its labels are kept
};

// State of `image` from its files: the label state (LabelStore::GetLabelState) decides once a
// label file exists; without one, a .meta file makes the image pending review. This matches
// LabelStore::IsUnreviewed, so the images Next Unreviewed visits are untouched or pending.
ImageState ImageStateFromLabels(const LabelStore& labels, const QString& image);
// Short user-facing name ("Annotated", ...).
QString ImageStateName(ImageState state);

// The project's images with a cached review state, for the image list dock. No widgets and no
// file access of its own: states come from the injected function, called once per image by
// SetImages()/RefreshAll() and once by RefreshImage(), never by data(), so painting a list of
// 10 000 images reads no file.
//
// Roles: DisplayRole "<1-based number>  <file name>", DecorationRole a QColor per state (the
// view paints it as a colored square), ToolTipRole "<file name> - <state>", kStateRole the
// ImageState as int, kNameRole the file name.
class ImageListModel : public QAbstractListModel
{
  Q_OBJECT

 public:
  static constexpr int kStateRole = Qt::UserRole + 1;
  static constexpr int kNameRole = Qt::UserRole + 2;

  using StateFunction = std::function<ImageState(const QString& image)>;

  explicit ImageListModel(StateFunction state_of, QObject* parent = nullptr);

  // Replaces the list (model reset) and reads every state.
  void SetImages(const QStringList& images);
  // Re-reads the state of `image` (a file name or a path; only the file name is matched).
  // Unknown images are ignored.
  void RefreshImage(const QString& image);
  // Re-reads every state; rows whose state changed get dataChanged, nothing is reset.
  void RefreshAll();

  const QStringList& Images() const { return images_; }
  ImageState StateAt(int row) const { return states_.at(row); }
  // Row of the file name of `image`, or -1.
  int RowOf(const QString& image) const;

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

 private:
  StateFunction state_of_;
  QStringList images_;
  QVector<ImageState> states_;
  QHash<QString, int> row_of_;  // file name -> row
};

// Filters ImageListModel rows by state and by a case-insensitive file name substring.
class ImageListFilterModel : public QSortFilterProxyModel
{
  Q_OBJECT

 public:
  explicit ImageListFilterModel(QObject* parent = nullptr);

  // std::nullopt shows every state.
  void SetStateFilter(std::optional<ImageState> state);
  std::optional<ImageState> StateFilter() const { return state_filter_; }
  // Empty shows every name.
  void SetNameFilter(const QString& text);
  const QString& NameFilter() const { return name_filter_; }

 protected:
  bool filterAcceptsRow(int source_row, const QModelIndex& source_parent) const override;

 private:
  std::optional<ImageState> state_filter_;
  QString name_filter_;
};

#endif  // IMAGELISTMODEL_H
