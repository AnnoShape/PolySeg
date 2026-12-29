#ifndef IMAGELISTDOCK_H
#define IMAGELISTDOCK_H

#include <QDockWidget>

class ImageListFilterModel;
class ImageListModel;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QModelIndex;

// Dockable list of the project's images with a state marker per image and filters by state
// and by name (PS-906). It only shows `model` (owned by the caller) and reports activations;
// MainWindow loads the image through its normal navigation path.
class ImageListDock : public QDockWidget
{
  Q_OBJECT

 public:
  explicit ImageListDock(ImageListModel* model, QWidget* parent = nullptr);

  // Marks the image at `row` of the model as the shown one (selects and scrolls to it when the
  // filters let it through); -1 clears the mark.
  void SetCurrentImage(int row);

  QListView* View() const { return view_; }
  QLineEdit* NameFilterEdit() const { return name_filter_; }
  QComboBox* StateFilterCombo() const { return state_filter_; }
  ImageListFilterModel* FilterModel() const { return filter_model_; }

 signals:
  // The user clicked or activated (Enter, double click) the image at `row` of the model.
  void ImageActivated(int row);

 private:
  void OnStateFilterChanged(int combo_index);
  void OnViewActivated(const QModelIndex& proxy_index);
  // Re-applies the current image mark and the count after the shown rows changed.
  void UpdateShownRows();

  ImageListModel* model_;
  ImageListFilterModel* filter_model_;
  QLineEdit* name_filter_;
  QComboBox* state_filter_;
  QListView* view_;
  QLabel* count_label_;
  int current_row_ = -1;
};

#endif  // IMAGELISTDOCK_H
